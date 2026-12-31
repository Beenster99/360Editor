#include "app/Help.h"
#include "app/Session.h"
#include "app/SpeedTest.h"
#include "app/ToolTest.h"
#include "highlights/HighlightTest.h"
#include "light/LightTest.h"
#include "speech/SpeechTest.h"
#include "track/TrackTest.h"
#include "words/SubtitleTest.h"

#include <QCommandLineParser>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QPalette>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QStandardPaths>
#include <QTimer>
#include <algorithm>

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    app.setApplicationName("360Editor");
    app.setApplicationDisplayName("360Editor " E360_VERSION);
    app.setApplicationVersion(E360_VERSION);
    app.setOrganizationName("360Editor");
    QQuickStyle::setStyle("Basic");
    QPalette palette = app.palette();
    palette.setColor(QPalette::Link, QColor("#4c9ffe"));  // links inside help pages
    app.setPalette(palette);

    QCommandLineParser args;
    args.addPositionalArgument("files", "Clips or a project to open.");
    const QCommandLineOption shot("screenshot", "Save a picture of the window to <file> and quit.", "file");
    const QCommandLineOption after("after", "Seconds to wait before the screenshot.", "seconds", "2");
    const QCommandLineOption play("play", "Start playing straight away.");
    const QCommandLineOption help("show-help", "Open the help at <page>, such as 01-start.", "page");
    const QCommandLineOption speed("speed-test", "Play the clip or project, write how it went to <file> and quit.", "file");
    const QCommandLineOption seconds("seconds", "How long --speed-test plays.", "seconds", "15");
    const QCommandLineOption match("match", "Match the colours to those of <clip>, for use with --screenshot.", "clip");
    const QCommandLineOption exportTo("export", "Export the clip or project to <file> with the standard settings and quit.", "file");
    const QCommandLineOption h264("export-h264", "Use H.264 for --export instead of H.265.");
    const QCommandLineOption trackTest("track-test", "Track a subject from the start of the clip, write how it went to <file> and quit.", "file");
    const QCommandLineOption at("at", "Where the --track-test subject is: pan and tilt in degrees.", "pan,tilt", "0,0");
    const QCommandLineOption processor("track-on-processor", "Track without the graphics card.");
    const QCommandLineOption format("export-format", "The --export format: h265, h264, h265-10bit or prores.", "name", "h265");
    const QCommandLineOption speechTest("speech-test", "Find speech in the sound of the files, write where it is to <file> and quit.", "file");
    const QCommandLineOption subtitles("subtitles", "Write down what is said in the clip as subtitles in <file> and quit.", "file");
    const QCommandLineOption lightTest("light-test", "Make a light copy of the clip, write how that went to <file> and quit. The copy is deleted.", "file");
    const QCommandLineOption shape("export-shape", "The --export shape, instead of the project's: 16:9, 9:16, 1:1 or 360.", "name");
    const QCommandLineOption handOver("hand-over", "Make a folder for another editor inside <folder>, with the --export-format, and quit.", "folder");
    const QCommandLineOption highlightTest("highlight-test", "Find the best moments of the clips, write where they are to <file> and quit.", "file");
    const QCommandLineOption useTool("use-tool", "Use a tool on the clip or project and quit: moves, travel or even. Needs --save-to.", "name");
    const QCommandLineOption saveTo("save-to", "Where --use-tool writes the project it made, with a report beside it.", "file");
    args.addOptions({useTool, saveTo, subtitles, lightTest, handOver, shape, format, speechTest, highlightTest, trackTest, at, processor, h264, shot, after, play, help, exportTo, speed, seconds, match});
    args.addHelpOption();
    args.addVersionOption();
    args.process(app);

    if (args.isSet(speechTest)) return e360::runSpeechTest(args.positionalArguments(), args.value(speechTest));

    if (args.isSet(subtitles)) return e360::runSubtitles(args.positionalArguments().value(0), args.value(subtitles));
    if (args.isSet(highlightTest)) return e360::runHighlightTest(args.positionalArguments(), args.value(highlightTest), args.isSet(processor));

    if (args.isSet(lightTest)) return e360::runLightTest(args.positionalArguments().value(0), args.value(lightTest));

    qmlRegisterType<e360::SphereView>("E360", 1, 0, "SphereView");
    // A person at the window, not a run that tries something out and quits.
    const bool person = !args.isSet(shot) && !args.isSet(speed) && !args.isSet(exportTo) && !args.isSet(handOver) && !args.isSet(trackTest) && !args.isSet(useTool);
    const QString kept = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    e360::Session session;
    if (person) session.keepJournal(kept + "/journal", "360Editor " E360_VERSION);
    e360::Player& player = session.player;
    e360::Project& project = session.project;
    e360::Exporter& exporter = session.exporter;
    e360::Tracker& tracker = session.tracker;
    if (args.isSet(processor)) {  // otherwise as in the settings
        tracker.useProcessor(true);
        session.reframe.useProcessor(true);
        session.highlights.useProcessor(true);
    }
    session.sceneSearch.keepIn(kept + "/described");
    session.highlights.keepIn(kept + "/seen");
    e360::Help pages;
    QQmlApplicationEngine engine;
    session.give(engine.rootContext());
    engine.rootContext()->setContextProperty("help", &pages);
    engine.rootContext()->setContextProperty("appVersion", E360_VERSION);
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app, [] { QCoreApplication::exit(1); },
                     Qt::QueuedConnection);
    engine.load(QUrl("qrc:/ui/Main.qml"));
    if (engine.rootObjects().isEmpty()) return 1;
    if (person) {
        session.recovery.start(kept + "/unsaved");
        session.steps.begin();
        // Unsaved work comes first, and so does a file the program was started with.
        if (const QVariantList last = session.recent.projects(); session.settings.openLast() && !last.isEmpty() && args.positionalArguments().isEmpty() && session.recovery.found().isEmpty())
            project.open(last.first().toMap()["url"].toUrl());
    }

    const bool testsProject = args.positionalArguments().value(0).endsWith(".360project", Qt::CaseInsensitive);
    if (args.isSet(speed) && !args.positionalArguments().isEmpty())
        e360::runSpeedTest(player, testsProject ? QString() : args.positionalArguments().first(), args.value(speed), args.value(seconds).toDouble());
    if (args.isSet(speed) && !testsProject) {
        // The test opens the clip itself.
    } else if (!args.positionalArguments().isEmpty()) {
        QList<QUrl> files;
        for (const QString& file : args.positionalArguments()) files << QUrl::fromLocalFile(QFileInfo(file).absoluteFilePath());
        // Without a person there is nobody to put the clip on the timeline.
        if (!person && files.size() == 1) project.openAsVideo(files.first());
        else project.openAll(files);
        if (args.isSet(play))
            QObject::connect(&player, &e360::Player::clipChanged, &player, [&] { if (player.loaded() && !player.loading()) player.play(); });
    }
    if (args.isSet(match))
        QObject::connect(&player, &e360::Player::presented, &session.colors, [&] {
            session.colors.matchTo(QUrl::fromLocalFile(QFileInfo(args.value(match)).absoluteFilePath()));
        }, Qt::ConnectionType(Qt::QueuedConnection | Qt::SingleShotConnection));
    if (args.isSet(trackTest)) {
        const QStringList where = args.value(at).split(',');
        e360::runTrackTest(player, tracker, where.value(0).toDouble(), where.value(1).toDouble(), args.value(trackTest));
    }
    if (args.isSet(useTool) && (!args.isSet(saveTo) || !e360::runToolTest(session, args.value(useTool), QFileInfo(args.value(saveTo)).absoluteFilePath()))) return 1;
    if (args.isSet(exportTo) || args.isSet(handOver)) {
        const auto begin = [&, started = false]() mutable {
            if (!player.loading() && !player.error().isEmpty()) return QCoreApplication::exit(1);
            if (started || !exporter.ready()) return;
            started = true;
            const auto chosen = QStringList{"h265", "h264", "h265-10bit", "prores"}.indexOf(args.isSet(h264) ? "h264" : args.value(format));
            if (chosen < 0) return QCoreApplication::exit(1);
            exporter.setFormat(int(chosen));
            if (args.isSet(shape)) {
                exporter.setShape(args.value(shape), true);
                for (const QString& other : exporter.shapes())
                    if (other != args.value(shape)) exporter.setShape(other, false);
                if (exporter.shapes() != QStringList{args.value(shape)}) return QCoreApplication::exit(1);
            }
            exporter.setHandoff(args.isSet(handOver));
            exporter.run(QUrl::fromLocalFile(QFileInfo(args.isSet(handOver) ? args.value(handOver) + "/x" : args.value(exportTo)).absoluteFilePath()));
        };
        QObject::connect(&exporter, &e360::Exporter::settingsChanged, &app, begin, Qt::QueuedConnection);
        QObject::connect(&exporter, &e360::Exporter::finished, &app, [](bool ok) { QCoreApplication::exit(ok ? 0 : 1); },
                         Qt::QueuedConnection);
    }
    if (args.isSet(help)) QMetaObject::invokeMethod(engine.rootObjects().first(), "showHelp", Q_ARG(QVariant, args.value(help)));
    if (args.isSet(shot))
        QTimer::singleShot(int(args.value(after).toDouble() * 1000), &app, [&] {
            QQuickWindow* window = nullptr;
            for (auto* w : app.topLevelWindows())
                if (auto* q = qobject_cast<QQuickWindow*>(w); q && q->isVisible() && (!window || args.isSet(help))) window = q;
            const bool ok = window && window->grabWindow().save(args.value(shot));
            QCoreApplication::exit(ok ? 0 : 1);
        });
    return app.exec();
}
