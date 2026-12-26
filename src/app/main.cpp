#include "app/Help.h"
#include "app/Player.h"
#include "app/SpeedTest.h"
#include "render/SphereView.h"

#include <QCommandLineParser>
#include <QGuiApplication>
#include <QImage>
#include <QPalette>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTimer>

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
    args.addPositionalArgument("clip", "A clip to open.");
    const QCommandLineOption shot("screenshot", "Save a picture of the window to <file> and quit.", "file");
    const QCommandLineOption after("after", "Seconds to wait before the screenshot.", "seconds", "2");
    const QCommandLineOption play("play", "Start playing straight away.");
    const QCommandLineOption help("show-help", "Open the help window.");
    const QCommandLineOption speed("speed-test", "Play the clip for 15 seconds, write how it went to <file> and quit.", "file");
    args.addOptions({shot, after, play, help, speed});
    args.addHelpOption();
    args.addVersionOption();
    args.process(app);

    qmlRegisterType<e360::SphereView>("E360", 1, 0, "SphereView");
    e360::Player player;
    e360::Help pages;
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("player", &player);
    engine.rootContext()->setContextProperty("help", &pages);
    engine.rootContext()->setContextProperty("appVersion", E360_VERSION);
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app, [] { QCoreApplication::exit(1); },
                     Qt::QueuedConnection);
    engine.load(QUrl("qrc:/ui/Main.qml"));
    if (engine.rootObjects().isEmpty()) return 1;

    if (args.isSet(speed) && !args.positionalArguments().isEmpty()) {
        e360::runSpeedTest(player, args.positionalArguments().first(), args.value(speed), 15);
    } else if (!args.positionalArguments().isEmpty()) {
        player.open(QUrl::fromLocalFile(args.positionalArguments().first()));
        if (args.isSet(play))
            QObject::connect(&player, &e360::Player::clipChanged, &player, [&] { if (player.loaded() && !player.loading()) player.play(); });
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
