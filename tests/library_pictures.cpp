// Takes the small pictures of the libraries, in src/app/library, by drawing a clip with each effect and filter. Not a test.
#include "app/Session.h"
#include "Hands.h"

#include <QDir>
#include <QGuiApplication>
#include <QImage>
#include <QQmlContext>
#include <QSettings>

using namespace e360;

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    if (argc < 3) return std::puts("library_pictures landscape.osv src/app/library"), 2;
    before = qInstallMessageHandler(listen);
    app.setOrganizationName("360Editor-test");
    app.setApplicationName("library-pictures");
    QSettings().clear();
    const QDir out(argv[2]);
    QQuickWindow home;
    home.resize(960, 540);
    Session session;
    auto* view = new SphereView(home.contentItem());
    view->setSize({960, 540});
    session.player.setView(view);
    home.show();
    window = &home;
    if (!QTest::qWaitForWindowExposed(window)) return 2;
    Project& project = session.project;
    project.openAsVideo(QUrl::fromLocalFile(QString::fromLocal8Bit(argv[1])));
    if (!QTest::qWaitFor([&] { return session.player.loaded() && !session.player.loading() && view->shown(); }, 30000)) return 1;
    const auto take = [&](const QString& name) {
        QTest::qWait(500);
        check(home.grabWindow().scaled(256, 144, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).save(out.filePath(name + ".jpg"), "JPG", 84), "writes " + name);
    };
    const auto look = [&](double yaw, double pitch, double fov) { view->setYaw(yaw), view->setPitch(pitch), view->setFov(fov); };
    // The two of a transition should not look alike.
    project.applyPreset(3);
    session.colors.set("filter", "warm");
    take("old");
    session.colors.set("filter", "");
    project.applyPreset(0);
    look(-20, 6, 80);
    take("fresh");
    // Stronger than they start, as the pictures are so small.
    for (const auto& [name, much] : {std::pair{"blur", 0.6}, {"softEdges", 1.0}, {"sharpen", 1.0}, {"glow", 1.0}, {"vignette", 1.0}, {"grain", 1.0}, {"fringe", 1.0}, {"pixelate", 0.6}}) {
        project.setSetting(QString("effect.") + name, much);
        take(name);
        project.clearSettings("effect.");
    }
    for (const QVariant& f : session.colors.filters()) {
        const QString id = f.toMap()["id"].toString();
        session.colors.set("filter", id);
        take(id);
    }
    return failures != 0;
}
