#include "app/Help.h"
#include "app/Player.h"
#include "app/SpeedTest.h"
#include "color/Colors.h"
#include "export/Exporter.h"
#include "project/Project.h"
#include "render/SphereView.h"
#include "track/TrackTest.h"

#include <QCommandLineParser>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QPalette>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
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
    args.addPositionalArgument("file", "A clip or project to open.");
    const QCommandLineOption shot("screenshot", "Save a picture of the window to <file> and quit.", "file");
    const QCommandLineOption after("after", "Seconds to wait before the screenshot.", "seconds", "2");
    const QCommandLineOption play("play", "Start playing straight away.");
    const QCommandLineOption help("show-help", "Open the help window.");
    const QCommandLineOption speed("speed-test", "Play the clip for 15 seconds, write how it went to <file> and quit.", "file");
    const QCommandLineOption exportTo("export", "Export the clip or project to <file> with the standard settings and quit.", "file");
    const QCommandLineOption h264("export-h264", "Use H.264 for --export instead of H.265.");
    const QCommandLineOption trackTest("track-test", "Track a subject from the start of the clip, write how it went to <file> and quit.", "file");
    const QCommandLineOption at("at", "Where the --track-test subject is: pan and tilt in degrees.", "pan,tilt", "0,0");
    const QCommandLineOption processor("track-on-processor", "Track without the graphics card.");
    const QCommandLineOption format("export-format", "The --export format: h265, h264, h265-10bit or prores.", "name", "h265");
    args.addOptions({format, trackTest, at, processor, h264, shot, after, play, help, exportTo, speed});
    args.addHelpOption();
    args.addVersionOption();
    args.process(app);

    qmlRegisterType<e360::SphereView>("E360", 1, 0, "SphereView");
    e360::Player player;
    e360::Project project(&player);
    e360::Exporter exporter(&player);
    // The project knows what to export; the exporter knows how.
    const auto syncExport = [&] {
        const auto& state = project.state();
        exporter.setStart(state.trimStart);
        exporter.setEnd(std::max(0.0, state.trimEnd));  // negative when the end is not trimmed
        exporter.setShape(state.shape);
    };
    QObject::connect(&project, &e360::Project::changed, &exporter, syncExport);
    QObject::connect(&exporter, &e360::Exporter::starting, &project, [&] {
        syncExport();
        exporter.setCamera(project.camera());
    });
    // The preview holds the look, and the exporter copies it from there.
    const auto syncLook = [&] {
        if (auto* view = player.view())
            view->setJoin({project.setting("alignJoin", true).toBool(), project.setting("evenJoin", true).toBool()});
    };
    QObject::connect(&project, &e360::Project::changed, &app, syncLook);
    QObject::connect(&player, &e360::Player::viewChanged, &app, syncLook);
    e360::Colors colors(&player, &project);
    e360::Tracker tracker(&player, &project);
    tracker.useProcessor(args.isSet(processor));
    e360::Help pages;
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("player", &player);
    engine.rootContext()->setContextProperty("project", &project);
    engine.rootContext()->setContextProperty("exporter", &exporter);
    engine.rootContext()->setContextProperty("tracker", &tracker);
    engine.rootContext()->setContextProperty("colors", &colors);
    engine.rootContext()->setContextProperty("help", &pages);
    engine.rootContext()->setContextProperty("appVersion", E360_VERSION);
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app, [] { QCoreApplication::exit(1); },
                     Qt::QueuedConnection);
    engine.load(QUrl("qrc:/ui/Main.qml"));
    if (engine.rootObjects().isEmpty()) return 1;

    if (args.isSet(speed) && !args.positionalArguments().isEmpty()) {
        e360::runSpeedTest(player, args.positionalArguments().first(), args.value(speed), 15);
    } else if (!args.positionalArguments().isEmpty()) {
        project.open(QUrl::fromLocalFile(args.positionalArguments().first()));
        if (args.isSet(play))
            QObject::connect(&player, &e360::Player::clipChanged, &player, [&] { if (player.loaded() && !player.loading()) player.play(); });
    }
    if (args.isSet(trackTest)) {
        const QStringList where = args.value(at).split(',');
        e360::runTrackTest(player, tracker, where.value(0).toDouble(), where.value(1).toDouble(), args.value(trackTest));
    }
    if (args.isSet(exportTo)) {
        const auto begin = [&, started = false]() mutable {
            if (!player.loading() && !player.error().isEmpty()) return QCoreApplication::exit(1);
            if (started || !exporter.ready()) return;
            started = true;
            const auto chosen = QStringList{"h265", "h264", "h265-10bit", "prores"}.indexOf(args.isSet(h264) ? "h264" : args.value(format));
            if (chosen < 0) return QCoreApplication::exit(1);
            exporter.setFormat(int(chosen));
            exporter.run(QUrl::fromLocalFile(QFileInfo(args.value(exportTo)).absoluteFilePath()));
        };
        QObject::connect(&exporter, &e360::Exporter::settingsChanged, &app, begin, Qt::QueuedConnection);
        QObject::connect(&exporter, &e360::Exporter::finished, &app, [](bool ok) { QCoreApplication::exit(ok ? 0 : 1); },
                         Qt::QueuedConnection);
    }
    if (args.isSet(help)) QMetaObject::invokeMethod(engine.rootObjects().first(), "showHelp");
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
