// The panels of the window: moved, folded, closed, resized and put in windows of their own with the mouse, and kept between runs.
// Saves pictures of the window in the folder E360_PICTURES names, if that is set.
#include "app/Help.h"
#include "app/Session.h"
#include "Hands.h"

#include <QDir>
#include <QGuiApplication>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QScopeGuard>
#include <QSettings>
#include <functional>
#include <memory>

using namespace e360;

static void picture(const QString& name) {
    const QString folder = qEnvironmentVariable("E360_PICTURES");
    if (folder.isEmpty()) return;
    QTest::qWait(700);
    check(window->grabWindow().save(QDir(folder).filePath(name + ".jpg"), "JPG", 88), "writes " + name);
}
static QRectF box(QQuickItem* i) { return i ? i->mapRectToScene({0, 0, i->width(), i->height()}) : QRectF(); }

// The program from start to end, as often as wanted.
struct Program {
    Session session;
    Help pages;
    QQmlApplicationEngine engine;
    bool ok = false;
    explicit Program(const QUrl& clip) {
        session.give(engine.rootContext());
        engine.rootContext()->setContextProperty("help", &pages);
        engine.rootContext()->setContextProperty("appVersion", "test");
        engine.load(QUrl("qrc:/ui/Main.qml"));
        if (engine.rootObjects().isEmpty()) return;
        window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        window->requestActivate();
        if (!QTest::qWaitForWindowExposed(window)) return;
        check(!find("Media base") && !find("Inspector"), "without a clip there are no panels");
        session.project.openAsVideo(clip);
        ok = QTest::qWaitFor([&] { return session.player.loaded() && !session.player.loading() && session.player.view()->shown(); }, 20000);
        QTest::qWait(300);
    }
    QQuickItem* view() { return session.player.view(); }
};

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    QGuiApplication app(argc, argv);
    if (argc < 2) return 2;
    before = qInstallMessageHandler(listen);
    app.setOrganizationName("360Editor-test");
    app.setApplicationName(QString("panels-%1").arg(app.applicationPid()));
    const auto forget = qScopeGuard([] { QSettings().clear(); });
    QQuickStyle::setStyle("Basic");
    qmlRegisterType<SphereView>("E360", 1, 0, "SphereView");
    const QUrl clip = QUrl::fromLocalFile(QString::fromLocal8Bit(argv[1]));
    const auto kept = [] { return QJsonDocument::fromJson(QSettings().value("window/panels").toString().toUtf8()).object(); };
    // Something of each panel, and what the tab says.
    const QString mediaThing = "Import", settingsThing = "Reset view";
    const auto side = [](const QString& words) { const QRectF b = box(find(words)); return b.isEmpty() ? QString("nowhere") : b.center().x() < window->width() / 2 ? QString("left") : QString("right"); };
    const auto lower = [](const QString& words) { return box(find(words)).center().y() > box(find("Undo")).top() - 45; };
    const auto otherWindow = [&](const QString& title) -> QQuickWindow* {
        for (auto* w : app.topLevelWindows())
            if (w != window && w->isVisible() && w->title() == title) return qobject_cast<QQuickWindow*>(w);
        return nullptr;
    };
    // The first is on the menu bar, the others in what opens: a panel's tab may have the same words.
    const auto menu = [](const QStringList& words) {
        for (const QString& w : words) {
            QQuickItem* entry = nullptr;
            for (auto* i : window->contentItem()->parentItem() ? window->contentItem()->parentItem()->childItems() : window->contentItem()->childItems())
                if (i->inherits("QQuickOverlay")) entry = find(i, w);
            if (entry) QTest::mouseClick(window, Qt::LeftButton, {}, middle(entry));
            else click(w);
            QTest::qWait(250);
        }
    };

    {
        // What an older or a damaged version left must not matter.
        QSettings().setValue("window/panels", R"({"order":{"left":["settings","settings","gone"],"right":7},"size":{"left":-5,"lower":"x"},"folded":3,"hidden":[1,null]})");
        Program p(clip);
        if (!p.ok) return 1;
        window->resize(1360, 820);
        QTest::qWait(200);
        check(side(settingsThing) == "left" && !find("Barrel roll") == false, "a layout from elsewhere is made whole");
        menu({"Window", "Reset the layout"});
        check(side(mediaThing) == "left" && side(settingsThing) == "right", "Reset puts everything where it was");
        picture("standard");

        // The edges.
        const double wide = p.view()->width(), high = box(find("Undo")).top();
        const QPoint edge = middle(need("Drag to make the left side wider or narrower"));
        drag(edge, edge + QPoint(80, 0));
        check(std::abs(middle(find("Drag to make the left side wider or narrower")).x() - edge.x() - 80) < 3, "the edge stays under the mouse");
        check(p.view()->width() < wide, "and the picture gets what is left");
        drag(middle(find("Drag to make the left side wider or narrower")), {5, edge.y()});
        check(box(find("Drag to make the left side wider or narrower")).left() >= 199, "a panel never gets too narrow to use");
        const QPoint sill = middle(need("Drag to make the timeline higher or lower"));
        drag(sill, sill - QPoint(0, 60));
        check(std::abs(box(find("Undo")).top() - high + 60) < 3, "the timeline gets higher");
        QTest::mouseDClick(window, Qt::LeftButton, {}, middle(find("Drag to make the timeline higher or lower")));
        QTest::qWait(100);
        check(std::abs(box(find("Undo")).top() - high) < 2, "a double click puts it back");

        // A tab dragged to another side, and among the tabs there.
        drag(middle(need("Media base")), middle(need("Inspector")) + QPoint(60, 200));
        check(side("Media base") == "right" && find(mediaThing) && !find(settingsThing), "the media base goes to the other side, in front");
        click("Inspector");
        check(find(settingsThing) && !find(mediaThing), "a click on a tab turns to it");
        const double tabsAt = box(find("Inspector")).left();
        drag(middle(need("Media base")), QPoint(int(tabsAt) + 4, middle(need("Inspector")).y()));
        check(box(find("Media base")).left() < box(find("Inspector")).left(), "and can stand before the other tab");
        picture("both-right");
        // Under the picture, beside the timeline.
        const QRectF tools = box(find("Undo"));
        drag(middle(need("Media base")), {60, int(tools.bottom()) + 60});
        check(side(mediaThing) == "left" && lower(mediaThing), "beside the timeline");
        check(box(find("Undo")).left() > 200, "which makes room");
        picture("lower");
        // Let go where nothing is, it stays.
        drag(middle(need("Media base")), middle(need("Undo")) + QPoint(300, 60));
        check(lower(mediaThing), "let go on the timeline it stays where it was");
    }
    QTest::qWait(50);
    {
        Program p(clip);
        if (!p.ok) return 1;
        window->resize(1360, 820);
        QTest::qWait(200);
        check(side(mediaThing) == "left" && lower(mediaThing), "the layout is there again in the next run");
        rightClick("Media base");
        click("Move to the left");
        QTest::qWait(200);
        check(side(mediaThing) == "left" && !lower(mediaThing), "a tab's menu moves it");

        // Folded, closed, and there again.
        click("Fold the inspector away");
        check(!find(settingsThing) && find("Show the inspector"), "a side folds to its buttons");
        menu({"Add", "Transcript and captions"});
        check(find("Transcript and captions") != nullptr, "what needs the inspector unfolds them");
        click("Back to the settings of the clip");
        rightClick("Media base");
        click("Close this panel");
        QTest::qWait(200);
        check(!find("Media base"), "a panel can be closed");
        menu({"Window", "Media base"});
        check(side(mediaThing) == "left", "and opened from the menu");
        menu({"Window", "Inspector"});
        check(!find(settingsThing), "which closes it as well");
        menu({"Window", "Inspector"});

        // A window of its own.
        drag(middle(need("Media base")), middle(p.view()));
        QTest::qWait(400);
        QQuickWindow* apart = otherWindow("Media base");
        check(apart != nullptr && !find("Media base"), "dropped on the picture it gets a window of its own");
        if (apart) {
            QQuickWindow* const editor = window;
            QTest::qWaitForWindowExposed(apart);
            window = apart;
            check(find(mediaThing) && box(find(mediaThing)).width() > 0, "with everything in it");
            QTest::keyClick(apart, Qt::Key_Space);
            check(p.session.player.playing(), "Space plays there too");
            p.session.player.pause();
            click("Put back");
            window = editor;
            QTest::qWait(200);
            check(side(mediaThing) == "left" && !otherWindow("Media base"), "and goes back");
        }

        // Down to the bottom of the window, and the ready-made layouts.
        const double shallow = box(find("Undo")).left();
        menu({"Window", "Left side down to the bottom"});
        check(box(find("Undo")).left() > shallow + 200 && box(find("Find highlights…")).bottom() > box(find("Undo")).bottom(), "a side goes down to the bottom");
        picture("tall");
        menu({"Window", "Save this layout…"});
        for (char c : std::string("Mine")) QTest::keyClick(window, c);
        click("Save layout");
        QTest::qWait(300);
        menu({"Window", "Layouts", "Big picture"});
        check(!find(mediaThing) && !find(settingsThing) && p.view()->mapToScene({0, 0}).x() > 40 && box(find("Show the inspector")).left() > window->width() - 50, "Big picture folds both sides");
        picture("big-picture");
        menu({"Window", "Layouts"});
        picture("menu");
        menu({"Mine"});
        check(box(find("Undo")).left() > shallow + 200, "a layout of one's own comes back");
        menu({"Window", "Save this layout…"});
        click("Delete the layout “Mine”");
        click("Close");
        QTest::qWait(300);
        menu({"Window", "Layouts"});
        check(!find("Mine"), "and can be deleted");
        QTest::keyClick(window, Qt::Key_Escape);
        QTest::keyClick(window, Qt::Key_Escape);
        QTest::qWait(300);
        menu({"Window", "Reset the layout"});

        // In a small window the left side folds by itself, and opens over the picture.
        for (const QSize size : {QSize(1028, 749), window->minimumSize()}) {
            window->resize(size);
            QTest::qWait(300);
            check(!find(mediaThing) && find(settingsThing) && p.view()->width() > 300, "one side folds in a small window");
            const double before = p.view()->width();
            click("Show the media base");
            check(find(mediaThing) && p.view()->width() == before, "and opens over the picture");
            for (const char* words : {"Import", "Fold the media base away", "Move or close this panel", "Help with this", "Export"})
                check(QRectF(0, 0, window->width(), window->height()).contains(box(find(words))), QString("\"%1\" fits in %2 x %3").arg(words).arg(size.width()).arg(size.height()));
            click("Fold the media base away");
            check(!find(mediaThing), "until it is folded again");
        }
        check(!kept()["folded"].toObject().contains("left"), "that is not kept as a wish");
        window->resize(1360, 820);
        QTest::qWait(200);
        check(find(mediaThing) != nullptr, "in a big window it is back");
    }
    for (const auto& c : complaints) check(false, c);
    std::puts(failures ? "FAILED" : "all good");
    return failures ? 1 : 0;
}
