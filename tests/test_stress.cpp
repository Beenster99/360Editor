// Uses everything at once in no particular order, as nobody would by plan, to find what only goes wrong together.
// The order comes from a seed, so what went wrong once can be repeated:
//   test_stress still.osv motion.osv --seed 7 --steps 5000
// A line is printed for every step with --tell.
#include "Band.h"
#include "Hands.h"
#include "Wav.h"
#include "app/Help.h"
#include "app/Session.h"
#include "project/ReadyMove.h"

#include <QCommandLineParser>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QRandomGenerator>
#include <QScopeGuard>
#include <QSettings>
#include <QTemporaryDir>
#include <algorithm>
#include <cmath>
#include <map>

using namespace e360;

namespace {

QRandomGenerator dice;
int upTo(int n) { return n > 0 ? int(dice.bounded(n)) : 0; }
double between(double a, double b) { return a + dice.generateDouble() * (b - a); }
QString oneOf(std::initializer_list<const char*> all) { return *(all.begin() + upTo(int(all.size()))); }

// Everything in sight that can be clicked, except what opens a window of the system, leaves the program or takes minutes.
void clickables(QQuickItem* in, QList<QQuickItem*>& out) {
    if (!in->isVisible() || !in->isEnabled()) return;
    static const QStringList leave{"Open", "Import", "Save", "Folder", "folder", "file", "Browse", "Choose a LUT", "Add music", "Music", "Add a GPS", "Exit", "Export",
                                   "Upload", "Sign", "Download", "Find highlights", "Find the highlights", "Google", "Locate", "Get a key", "Quit", "Close 360", "Suggest", "Write down", "Drop",
                                   "Choose…", "Source code", "Show the program"};
    if (in->inherits("QQuickAbstractButton")) {
        const QString words = in->property("text").toString() + ' ' + in->property("tip").toString();
        if (std::none_of(leave.begin(), leave.end(), [&](const QString& w) { return words.contains(w); })) out << in;
    }
    for (auto* child : in->childItems()) clickables(child, out);
}

}  // namespace

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    QGuiApplication app(argc, argv);
    before = qInstallMessageHandler(listen);
    app.setOrganizationName("360Editor-test");
    app.setApplicationName(QString("stress-%1").arg(app.applicationPid()));
    QCommandLineParser args;
    const QCommandLineOption seed("seed", "", "number", "1"), steps("steps", "", "number", "1200"), tell("tell", ""), large("large", "");
    args.addOptions({seed, steps, tell, large});
    args.process(app);
    const QStringList files = args.positionalArguments();
    if (files.size() < 2) return 2;
    dice.seed(args.value(seed).toUInt());
    const auto forget = qScopeGuard([] { QSettings().clear(); });
    QQuickStyle::setStyle("Basic");
    qmlRegisterType<SphereView>("E360", 1, 0, "SphereView");
    QTemporaryDir folder;
    Session session;
    session.light.setFolder(QUrl::fromLocalFile(folder.path()));
    const QUrl nowhere("http://127.0.0.1:1/");
    session.youtube.setPlaces({nowhere, nowhere, nowhere, "http://127.0.0.1:1"});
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
    if (!QTest::qWaitForWindowExposed(window)) return 2;
    session.recovery.start(folder.filePath("unsaved"), args.isSet(large) ? 5000 : 50);

    const QString music = folder.filePath("music.wav"), saved = folder.filePath("Stress.360project");
    writeWav(music.toStdU16String(), 48000 * 8, [](int64_t i) { return int16_t(std::clamp(band(double(i) / 48000, 0.2, 0.5), -1.0, 1.0) * 20000); });
    const QList<QUrl> clips{QUrl::fromLocalFile(files[0]), QUrl::fromLocalFile(files[1])};
    const auto section = [&] { return upTo(project.sectionCount() + 1) - upTo(8) / 7; };  // now and then one that isn't there

    const auto track = [&] { const auto all = project.tracks(); return upTo(12) ? all[upTo(int(all.size()))].toMap()["id"].toInt() : upTo(30); };

    struct Act {
        const char* name;
        int often;
        std::function<void()> what;
    };
    const std::vector<Act> acts{
        {"goTo", 10, [&] { project.goTo(between(-0.2, project.length() + 0.2), upTo(2)); }},
        {"step", 4, [&] { project.step(upTo(5) - 2); }},
        {"play", 6, [&] { project.togglePlay(); }},
        {"split", 5, [&] { project.split(); }},
        {"moveSection", 4, [&] { project.moveSection(section(), section()); }},
        {"removeSection", 3, [&] { project.removeSection(section()); }},
        {"dropSection", 5, [&] { const double t = between(-1, project.timelineLength() + 4); project.dropSection(section(), t, t - between(0, 2), between(0, 0.5), upTo(2) ? kMainTrack : track()); }},
        {"dropMedia", 3, [&] { if (project.sectionCount() < 12) project.dropMedia(upTo(project.mediaCount() + 1), between(-1, project.timelineLength() + 4), between(-1, 9), 0.1, upTo(2) ? kMainTrack : track()); }},
        {"addToTimeline", 5, [&] { if (project.sectionCount() < 12) project.addToTimeline(upTo(project.mediaCount())); }},
        {"addTrack", 2, [&] { if (project.tracks().size() < 9) project.addTrack(upTo(5) - 1); }},
        {"removeTrack", 1, [&] { project.removeTrack(track()); }},
        {"moveTrack", 2, [&] { project.moveTrack(track(), upTo(9) - 1); }},
        {"hideTrack", 2, [&] { project.setTrackHidden(track(), upTo(3) == 0); }},
        {"lockTrack", 3, [&] { project.setTrackLocked(track(), upTo(6) == 0); }},
        {"otherTrack", 3, [&] { upTo(2) ? project.setTitle(upTo(4), {{"track", track()}}) : project.setMusic(upTo(4), {{"track", track()}}); }},
        {"goToSection", 6, [&] { project.goToSection(section(), between(-1, project.timelineLength() + 1)); }},
        {"lookAt", 4, [&] { project.lookAt(upTo(project.mediaCount() + 1)); }},
        {"backToTimeline", 5, [&] { project.backToTimeline(section()); }},
        {"trimStart", 4, [&] { project.setTrimStart(between(-1, 5)); }},
        {"trimEnd", 4, [&] { project.setTrimEnd(between(-1, 5)); }},
        {"trimHere", 3, [&] { upTo(2) ? project.trimStartHere() : project.trimEndHere(); }},
        {"clearTrim", 3, [&] { project.clearTrim(); }},
        {"speed", 4, [&] { project.setSpeed(std::pow(2, between(-3, 4)), std::pow(2, between(-3, 4))); }},
        {"plainSpeed", 2, [&] { project.setSpeed(1, 1); }},
        {"entrance", 5, [&] { project.setEntrance(section(), upTo(kBlendCount), between(0, 6)); }},
        {"fadeOut", 1, [&] { project.setFadeOut(between(0, 3)); }},
        {"addTitle", 3, [&] { project.addTitle(); }},
        {"setTitle", 4, [&] { project.setTitle(upTo(4), {{"start", between(-1, 20)}, {"seconds", between(0, 9)}, {"text", oneOf({"", "Ride", "A\nB\nC", "\xd7\xa9\xd7\x9c\xd7\x95\xd7\x9d", "\xf0\x9f\x8f\x8d"})}, {"size", between(-5, 60)}, {"x", between(-1, 2)}, {"back", upTo(5)}}); }},
        {"selectTitle", 2, [&] { project.selectTitle(upTo(4) - 1); }},
        {"removeTitle", 1, [&] { project.removeTitle(upTo(3)); }},
        {"addMusic", 1, [&] { if (project.musics().size() < 3) project.addMusic({QUrl::fromLocalFile(music)}); }},
        {"setMusic", 3, [&] { project.setMusic(upTo(3), {{"start", between(-1, 12)}, {"from", between(-1, 8)}, {"seconds", between(-1, 9)}, {"fadeIn", between(0, 5)}, {"beat", upTo(2)}}); }},
        {"removeMusic", 1, [&] { project.removeMusic(upTo(3)); }},
        {"splitSound", 3, [&] { if (project.musics().size() < 8) project.splitSound(section()); }},
        {"cutMusic", 2, [&] { if (project.musics().size() < 8) project.cutMusic(upTo(4), between(0, project.timelineLength())); }},
        {"cutAt", 4, [&] { if (project.sectionCount() < 12 && project.musics().size() < 8 && project.titles().size() < 8) project.cutAt(oneOf({"section", "title", "music"}), upTo(4), between(0, project.timelineLength())); }},
        {"copy", 3, [&] { project.copy(oneOf({"section", "title", "music"}), upTo(4)); }},
        {"cutOff", 2, [&] { project.cut(oneOf({"section", "title", "music"}), upTo(4)); }},
        {"paste", 4, [&] { if (project.sectionCount() < 12 && project.musics().size() < 8 && project.titles().size() < 8) project.paste(); }},
        {"setLength", 3, [&] { project.setLength(oneOf({"section", "title", "music"}), upTo(4), between(-0.5, 9), upTo(2)); }},
        {"setLabel", 2, [&] { project.setLabel(oneOf({"section", "title", "music"}), upTo(4), oneOf({"", "red", "teal", "none of them"})); }},
        {"removeFromBase", 1, [&] { project.removeFromBase(project.fileOf(oneOf({"section", "music"}), upTo(4))); }},
        {"cleanSound", 1, [&] { project.setMusic(upTo(4), {{"wind", between(0, 1)}}); }},
        {"joinSound", 1, [&] { project.joinSound(upTo(5)); }},
        {"addChapter", 1, [&] { project.addChapter(); }},
        {"setChapter", 1, [&] { project.setChapter(upTo(4), {{"start", between(-1, 20)}, {"name", "Pass"}}); }},
        {"addKeyframe", 6, [&] { project.addKeyframe(); }},
        {"removeKeyframe", 3, [&] { project.removeKeyframe(upTo(5)); }},
        {"clearKeyframes", 1, [&] { project.clearKeyframes(); }},
        {"moveKeyframe", 3, [&] { project.moveKeyframe(upTo(5), between(-1, 5)); }},
        {"setMove", 3, [&] { project.setMove(upTo(5) - 1, upTo(kEaseCount), {between(-1, 2), between(-1, 2), between(-1, 2), between(-1, 2)}); }},
        {"readyMove", 2, [&] { project.addReadyMove(upTo(kReadyMoveCount), between(0, 4), upTo(2)); }},
        {"preset", 2, [&] { project.applyPreset(upTo(kPresetCount)); }},
        {"turn", 5, [&] { player.view()->drag(between(-300, 300), between(-300, 300)); }},
        {"resetView", 1, [&] { project.resetView(); }},
        {"shape", 2, [&] { project.setShape(oneOf({"16:9", "9:16", "1:1"})); }},
        {"effect", 4, [&] { project.setSetting(QString("effect.") + kEffectNames[size_t(upTo(int(EffectSettings().amount.size())))], between(-0.2, 1.2)); }},
        {"colour", 3, [&] { session.colors.set(oneOf({"exposure", "contrast", "saturation", "temperature"}), between(-1, 1)); }},
        {"setting", 3, [&] { project.setSetting(oneOf({"volume", "motionBlur", "clean.wind", "clean.others", "clean.picture"}), between(0, 1)); }},
        {"tick", 2, [&] { project.setSetting(oneOf({"muted", "extraFrames", "alignJoin", "evenJoin"}), bool(upTo(2))); }},
        {"everywhere", 1, [&] { project.settingsEverywhere(oneOf({"effect.", "color."})); }},
        {"shadow", 1, [&] { session.shadow.pick(0.4, 0.5, 0.6, 0.8); }},
        {"steady", 3, [&] { StabilizeSettings s = player.stabilizeSettings(); s.steady = upTo(2); s.level = upTo(2); s.lockDirection = upTo(2); s.smoothness = between(0, 1); player.setStabilizeSettings(s); }},
        {"swapLenses", 1, [&] { player.setLensSwapped(!player.lensSwapped()); }},
        {"follow", 3, [&] {
             auto path = std::make_shared<SubjectPath>();
             const double from = between(0, 2);
             for (int i = 0; i < 20; ++i) {
                 const double a = i * 0.05, up = 0.2;
                 path->points.push_back({from + i * 0.1, {std::sin(a) * std::sqrt(1 - up * up), std::cos(a) * std::sqrt(1 - up * up), up}, 10});
             }
             path->end = from + 2;
             project.setPath(path);
         }},
        {"followToKeyframes", 1, [&] { project.followToKeyframes(); }},
        {"stopFollowing", 1, [&] { project.stopFollowing(); }},
        {"words", 1, [&] { project.setSetting("words.said", "40 70 One\n80 110 two\n120 150 three\n160 190 four.\n"); }},
        {"cutWords", 2, [&] { const int a = upTo(5); session.transcript.cut(a, a + upTo(2)); }},
        {"captions", 1, [&] { project.setCaptions({{"show", bool(upTo(2))}, {"amount", upTo(3)}}); }},
        {"cutOut", 1, [&] { const double a = between(0, project.length()); project.cutOut(a, a + between(0, 3)); }},
        {"undo", 12, [&] { for (int i = upTo(4); i >= 0; --i) project.undo(); }},
        {"redo", 6, [&] { for (int i = upTo(4); i >= 0; --i) project.redo(); }},
        {"import", 2, [&] { project.importClips(clips); }},
        {"removeMedia", 1, [&] { project.removeMedia(upTo(3)); }},
        {"save", 2, [&] { if (project.canSave()) project.saveAs(QUrl::fromLocalFile(saved)); }},
        {"open", 1, [&] { if (QFileInfo::exists(saved)) project.open(QUrl::fromLocalFile(saved)); }},
        {"openClips", 1, [&] { project.openAll(upTo(2) ? clips : QList<QUrl>{clips[upTo(2)]}); }},
        {"create", 1, [&] { project.create("16:9", 2160, 0); }},
        {"appSettings", 2, [&] {
             session.settings.setPlayMemory(upTo(4500));
             session.settings.setKeepOpen(upTo(5));
             session.settings.setGraphics(upTo(3));
             session.settings.setLevel(upTo(2));
         }},
        {"lightCopies", 1, [&] { session.light.making() ? session.light.stop() : session.light.make(); }},
        {"track", 1, [&] { session.tracker.running() ? session.tracker.stop() : session.tracker.pick(0.4, 0.4, 0.6, 0.6); }},
        {"suggest", 1, [&] { session.reframe.running() ? session.reframe.stop() : session.reframe.suggest(); }},
        {"travel", 1, [&] { session.travel.running() ? session.travel.stop() : session.travel.find(); }},
        {"listen", 1, [&] { upTo(2) ? session.voice.stop() : session.voice.listen(); }},
        {"voice", 1, [&] { session.voice.personHere(1); session.voice.make(); }},
        {"highlights", 1, [&] { session.highlights.running() ? session.highlights.stop() : session.highlights.find(); }},
        {"addHighlights", 1, [&] { if (project.sectionCount() < 12) session.highlights.add(); }},
        {"evenOut", 1, [&] { session.colors.evenOut(upTo(2)); }},
        {"beat", 2, [&] { upTo(2) ? session.rhythm.moveCuts(upTo(2)) : session.rhythm.evenSections(1 + upTo(4), upTo(2)); }},
        {"thumbnail", 2, [&] { session.thumbnail.show(); session.thumbnail.addWords(); session.thumbnail.turn(between(-1, 1), between(-1, 1)); }},
        {"export", 1, [&] { if (session.exporter.ready() && session.exporter.queue().size() < 3) { session.exporter.setSize(0); session.exporter.run(QUrl::fromLocalFile(folder.filePath("out.mp4"))); } }},
        {"stopExport", 2, [&] { session.exporter.giveUp(); session.exporter.clearFinished(); }},
        {"click", 30, [&] {
             QList<QQuickItem*> all;
             clickables(window->contentItem()->parentItem() ? window->contentItem()->parentItem() : window->contentItem(), all);
             if (all.isEmpty()) return;
             QQuickItem* item = all[upTo(int(all.size()))];
             const QPoint at = middle(item);
             if (args.isSet(tell)) std::printf("    \"%s\" \"%s\"\n", qPrintable(item->property("text").toString()), qPrintable(item->property("tip").toString()));
             if (window->contentItem()->contains(at)) QTest::mouseClick(window, Qt::LeftButton, {}, at);
         }},
        {"rightClick", 8, [&] { QTest::mouseClick(window, Qt::RightButton, {}, {upTo(window->width()), window->height() - 5 - upTo(230)}); }},
        {"drag", 6, [&] { const QPoint a(upTo(window->width()), 50 + upTo(window->height() - 60)); drag(a, {upTo(window->width()), std::clamp(a.y() + upTo(60) - 30, 50, window->height() - 5)}); }},
        {"key", 5, [&] { const Qt::Key keys[]{Qt::Key_Space, Qt::Key_Delete, Qt::Key_Left, Qt::Key_Right, Qt::Key_Home, Qt::Key_End, Qt::Key_Escape, Qt::Key_Tab, Qt::Key_Return, Qt::Key_A}; QTest::keyClick(window, keys[upTo(10)]); }},
        {"escape", 6, [&] { QTest::keyClick(window, Qt::Key_Escape); }},
        {"wait", 5, [&] { QTest::qWait(upTo(150)); }},
        {"settle", 3, [&] { QTest::qWaitFor([&] { return !player.loading(); }, 5000); }},
        {"resize", 1, [&] { window->resize(900 + upTo(700), 560 + upTo(400)); }},
    };
    // How long the window takes over one small change to a long edit. Dragging anything makes many of these a second.
    if (args.isSet(large)) {
        project.openAll(clips);
        QTest::qWaitFor([&] { return player.loaded() && !player.loading() && project.facts(clips[1].toLocalFile()).known; }, 20000);
        for (int i = 0; i < 150; ++i) project.addToTimeline(i % 2);
        project.backToTimeline(0);
        for (int i = 0; i < 40; ++i) { project.goTo(i * 5.0); project.addTitle(); project.addChapter(); }
        project.selectTitle(-1);
        project.addMusic({QUrl::fromLocalFile(music)});
        project.goTo(1);
        for (int i = 0; i < 30; ++i) {
            CameraTrack t;
            for (int k = 0; k < 60; ++k) t.insert({0.05 * k, {double(k), 0, 0, 90, 0}, Ease::Smooth});
            project.backToTimeline(i * 3);
            QTest::qWaitFor([&] { return !player.loading(); }, 5000);
            project.setTrack(t);
        }
        QTest::qWait(1500);
        const auto time = [&](const char* name, const std::function<void(int)>& what) {
            QElapsedTimer t;
            qint64 change = 0, all = 0;
            for (int i = 0; i < 20; ++i) {
                t.start();
                what(i);
                change += t.nsecsElapsed();
                QCoreApplication::processEvents();
                all += t.nsecsElapsed();
            }
            std::printf("%-12s %6.1f ms, %6.1f ms with drawing\n", name, double(change) / 2e7, double(all) / 2e7);
            QTest::qWait(300);
        };
        time("nothing", [](int) {});
        time("setting", [&](int i) { project.setSetting("effect.vignette", 0.3 + i * 0.01); });
        time("view", [&](int i) { player.view()->setYaw(i); });
        time("trim", [&](int i) { project.setTrimEnd(1.8 - i * 0.02); });
        time("title", [&](int i) { project.setTitle(3, {{"start", 10 + i * 0.05}}); });
        time("playhead", [&](int i) { project.goTo(1 + i * 0.01, true); });
        time("undo", [&](int) { project.undo(); });
        return 0;
    }

    int sum = 0;
    for (const Act& a : acts) sum += a.often;

    project.openAll(clips);
    QTest::qWaitFor([&] { return player.loaded() && !player.loading(); }, 20000);
    project.addToTimeline(0);
    project.addToTimeline(1);
    project.backToTimeline();

    QString last;
    const auto holds = [&](bool ok, const QString& what) {
        if (!ok) check(false, QString("%1, after %2").arg(what, last));
        return ok;
    };
    QElapsedTimer slow;
    const int count = args.value(steps).toInt();
    std::map<QString, int> longest;
    for (int i = 0; i < count && failures < 5; ++i) {
        int n = upTo(sum);
        const Act* act = acts.data();
        while (n >= act->often) n -= (act++)->often;
        last = QString("step %1, %2").arg(i).arg(act->name);
        if (args.isSet(tell)) std::printf("%s\n", qPrintable(last));
        slow.start();
        act->what();
        longest[act->name] = std::max(longest[act->name], int(slow.elapsed()));
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);

        // Whatever happened, the edit is one that can be shown, saved and opened again.
        const ProjectState& s = project.state();
        holds(std::isfinite(project.now()) && project.now() >= 0 && project.now() <= project.length() + 1, QString("the playhead is at %1 of %2").arg(project.now()).arg(project.length()));
        holds(project.sectionIndex() < project.sectionCount() && (project.previewing() || s.media.empty() || project.sectionIndex() >= 0), "the playhead is in a section");
        bool known = true;
        for (int k = 0; k < project.sectionCount(); ++k) {
            const Section& x = s.sections[size_t(k)];
            if (!isEmpty(x) && !project.facts(x.clip).known) { known = false; continue; }
            holds(project.lengthOfSection(k) > 0, QString("section %1 lasts a while").arg(k + 1));
            holds(trackOf(s.tracks, x.onTrack) && holdsClips(trackOf(s.tracks, x.onTrack)->kind), QString("section %1 is on a track for clips").arg(k + 1));
            if (k > 0 && x.onTrack != kMainTrack && s.sections[size_t(k) - 1].onTrack == x.onTrack && project.facts(s.sections[size_t(k) - 1].clip).known)
                holds(project.startOfSection(k) > project.startOfSection(k - 1) + project.lengthOfSection(k - 1) - 1e-6, QString("section %1 doesn't lie over the one before it").arg(k + 1));
        }
        // What shows is one row without a hole, from the start to the end.
        if (known && project.sectionCount() > 0) {
            double end = 0;
            for (const Showing& x : project.shots()) {
                holds(std::abs(x.start - end) < 1e-6 && x.length > 0, QString("what shows goes on at %1, not %2").arg(end).arg(x.start));
                end = x.start + x.length;
            }
            holds(std::abs(end - project.timelineLength()) < 1e-6, QString("what shows ends at %1 of %2").arg(end).arg(project.timelineLength()));
        }
        if (i % 25 == 0 && !s.media.empty()) {
            QString error;
            const QString copy = folder.filePath("copy.360project");
            holds(saveProject(copy, s, error), "it can be saved: " + error);
            auto back = loadProject(copy, error);
            holds(back && missingClip(*back).isEmpty(), "it can be opened again: " + error);
            const QString twice = folder.filePath("twice.360project");
            if (back) saveProject(twice, *back, error);
            const auto bytes = [](const QString& f) { QFile file(f); return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray(); };
            const QByteArray once = bytes(copy), again = bytes(twice);
            qsizetype apart = 0;
            while (apart < std::min(once.size(), again.size()) && once[apart] == again[apart]) ++apart;
            const auto near = [&](const QByteArray& b) { return QString::fromUtf8(b.mid(std::max<qsizetype>(0, apart - 150), 300)); };
            holds(once == again, "and is the same then, not\n" + near(once) + "\nand\n" + near(again));
        }
        if (!complaints.isEmpty()) {
            holds(false, "the window complains: " + complaints.join(" | "));
            complaints.clear();
        }
    }
    session.exporter.giveUp();
    // All the way back and forth.
    QTest::keyClick(window, Qt::Key_Escape);
    // What still works in the background changes the edit when it is done, and a new change leaves nothing to do again.
    session.reframe.stop();
    session.travel.stop();
    session.voice.stop();
    session.highlights.stop();
    check(QTest::qWaitFor([&] {
              return !player.loading() && !session.tracker.running() && !session.reframe.running() && !session.travel.running() && !session.voice.running() && !session.highlights.running() &&
                     !session.transcript.running() && !session.rhythm.running() && !session.colors.evening() && !session.colors.matching();
          }, 60000), "everything in the background comes to an end");
    const ProjectState end = project.state();
    const auto settle = [&] { QTest::qWaitFor([&] { return !player.loading(); }, 5000); };
    int back = 0;
    for (; back < 600 && project.canUndo(); ++back) { project.undo(); settle(); }
    for (; back > 0; --back) { project.redo(); settle(); }
    check(project.state() == end, "undoing everything and doing it again changes nothing");
    if (project.state() != end) {  // says what is different
        std::printf("%d of %d sections, %d of %d clips, %s to do again, %s\n", int(project.state().sections.size()), int(end.sections.size()), int(project.state().media.size()), int(end.media.size()),
                    project.canRedo() ? "more" : "nothing", player.loading() ? "loading" : "at rest");
        const auto text = [&](const ProjectState& s) {
            QString error;
            const QString name = folder.filePath("differs.360project");
            saveProject(name, s, error);
            QFile file(name);
            return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : error;
        };
        const QString before = text(end), after = text(project.state());
        qsizetype at = 0;
        while (at < std::min(before.size(), after.size()) && before[at] == after[at]) ++at;
        std::printf("was: %s\nis:  %s\n", qPrintable(before.mid(std::max<qsizetype>(0, at - 200), 400)), qPrintable(after.mid(std::max<qsizetype>(0, at - 200), 400)));
    }
    if (args.isSet(tell)) for (const auto& [name, ms] : longest) if (ms > 200) std::printf("%s took %d ms\n", qPrintable(name), ms);
    std::printf(failures ? "FAILED with seed %s\n" : "ok, seed %s\n", qPrintable(args.value(seed)));
    return failures ? 1 : 0;
}
