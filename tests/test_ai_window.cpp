// The AI panel in the real window, used with a mouse, with a stand-in for the services. Saves pictures of it in the folder
// E360_PICTURES names, if that is set: those of the help are made that way.
#include "app/Help.h"
#include "app/Session.h"
#include "FakeServer.h"
#include "Hands.h"

#include <QDir>
#include <QGuiApplication>
#include <QImage>
#include <QJsonArray>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QScopeGuard>
#include <QSettings>
#include <QTemporaryDir>
#include <algorithm>

using namespace e360;

static void picture(const QString& name) {
    const QString folder = qEnvironmentVariable("E360_PICTURES");
    if (folder.isEmpty()) return;
    QTest::mouseMove(window, {window->width() / 2, 60});
    QTest::qWait(900);
    check(window->grabWindow().save(QDir(folder).filePath(name + ".jpg"), "JPG", 86), "writes " + name);
}
// The parts of the panel, of which one is called like a menu.
static void open(const QString& part) {
    QQuickItem* panel = need("Keys, model and cost")->parentItem();
    QQuickItem* one = find(panel, part);
    check(one, part + " is in the panel");
    if (one) QTest::mouseClick(window, Qt::LeftButton, {}, middle(one)), QTest::qWait(60);
}
// Something in the panel, which scrolls.
static void reach(const QString& words) {
    QQuickItem* panel = need("Keys, model and cost")->parentItem()->parentItem();
    QQuickItem* one = find(panel, words);
    check(one, words + " is in the panel");
    if (!one) return;
    for (QQuickItem* p = one->parentItem(); p && p != panel; p = p->parentItem())
        if (p->inherits("QQuickFlickable") && p->height() < p->property("contentHeight").toDouble()) {
            const double y = one->mapToItem(p->property("contentItem").value<QQuickItem*>(), QPointF()).y();
            p->setProperty("contentY", std::clamp(y - 40, 0.0, p->property("contentHeight").toDouble() - p->height()));
        }
    QTest::qWait(60);
    check(one->isEnabled(), words + " can be used");
    QTest::mouseMove(window, middle(one));
    QTest::mouseClick(window, Qt::LeftButton, {}, middle(one));
    QTest::qWait(60);
}
static void type(const QString& where, const QString& text) {
    click(where);
    QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
    for (const QChar c : text) QTest::keyClick(window, c.toLatin1());
}
// Every button of the panel has to be inside the window.
static void fits(QQuickItem* in, const char* when) {
    if (!in->isVisible()) return;
    const QRectF r = in->mapRectToScene({0, 0, in->width(), in->height()});
    if (!in->property("text").toString().isEmpty() && in->width() > 0) check(r.left() >= 0 && r.right() <= window->width() + 0.5, QString("\"%1\" fits, %2").arg(in->property("text").toString(), when));
    for (auto* c : in->childItems()) fits(c, when);
}
static QJsonObject part(int number, double start, double end, double pan) {
    return {{"source", "clip"}, {"number", number}, {"start", start}, {"end", end}, {"speed", 1}, {"speed_at_end", 1}, {"transition", "none"}, {"transition_seconds", 1}, {"volume", 1}, {"adjust", QJsonArray{}},
            {"keyframes", QJsonArray{QJsonObject{{"time", start}, {"pan", pan}, {"tilt", 0}, {"roll", 0}, {"look", "flat"}, {"fov", 95}, {"move", "smooth"}}}}};
}
static QJsonObject plan(const char* name, const char* summary, const QJsonArray& parts, const char* leftOut = "") {
    return {{"name", name}, {"summary", summary}, {"left_out", leftOut}, {"parts", parts}, {"keep_titles", true}, {"new_titles", QJsonArray{}}, {"captions", "keep"}, {"fade_out_seconds", 0}};
}

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    QGuiApplication app(argc, argv);
    if (argc < 3) return 2;
    before = qInstallMessageHandler(listen);
    app.setOrganizationName("360Editor-test");
    app.setApplicationName(QString("ai-window-%1").arg(app.applicationPid()));
    const auto forget = qScopeGuard([] { QSettings().clear(); });
    QQuickStyle::setStyle("Basic");
    qmlRegisterType<SphereView>("E360", 1, 0, "SphereView");
    FakeServer claude, eleven;
    QTemporaryDir dir;
    Session session;
    session.ai.setKeys(std::make_unique<ShortMemory>());
    session.ai.setServer(claude.url());
    session.voiceOver.setServer(eleven.url());
    session.voiceOver.setFolder(dir.filePath("voice"));
    Project& project = session.project;
    Player& player = session.player;
    Help pages;
    QQmlApplicationEngine engine;
    session.give(engine.rootContext());
    engine.rootContext()->setContextProperty("help", &pages);
    engine.rootContext()->setContextProperty("appVersion", "test");
    engine.load(QUrl("qrc:/ui/Main.qml"));
    if (engine.rootObjects().isEmpty()) return 1;
    window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
    if (qEnvironmentVariableIsEmpty("E360_PICTURES")) window->resize(1028, 749);  // as on the build server
    window->requestActivate();
    if (!QTest::qWaitForWindowExposed(window)) return 2;
    const auto until = [](auto&& f) { return QTest::qWaitFor(f, 20000); };
    const auto settled = [&] { return until([&] { return project.timelineReady() && player.settled(); }); };
    project.openAsVideo(QUrl::fromLocalFile(QString::fromLocal8Bit(argv[1])));
    if (!settled()) return std::printf("FAIL no clip\n"), 1;
    project.importClips({QUrl::fromLocalFile(QString::fromLocal8Bit(argv[2]))});
    check(until([&] { return project.mediaCount() == 2 && project.facts(project.state().media[1].clip).known; }), "two clips");
    const double first = project.facts(project.state().media[0].clip).duration, second = project.facts(project.state().media[1].clip).duration;

    // Without a key there is one thing to do, and the rest of the window is as ever.
    click("AI");
    click("Edit by describing…");
    QTest::qWait(300);
    need("Edit by saying what you want");
    check(find("Connect Claude…") && !find("Edit my video"), "a key first");
    for (const char* page : {"Search", "Write", "Voice", "Edit"}) open(page), fits(window->contentItem(), page);
    click("Connect Claude…");
    need("App settings");
    QTest::qWait(300);
    check(find("Connect") && !find("Connect")->isEnabled(), "the settings of the program ask for it");
    picture("ai-connect");
    claude.answer = [](const Asked&) { return Reply{401, "{}"}; };
    type("Your Claude key", "sk-wrong");
    click("Connect");
    check(until([&] { return !session.ai.checking(); }) && find(session.ai.problem()), "a wrong key is said to be wrong");
    claude.answer = [](const Asked&) { return Reply{200, "{}"}; };
    type("Your Claude key", "sk-right-1234");
    click("Connect");
    need("Connected. Your key ends in 1234.");
    click("Close");
    need("Edit my video");
    QTest::qWait(300);

    // One edit, at once.
    claude.answer = [&](const Asked&) {
        return said(QJsonObject{{"answer", ""}, {"edits", QJsonArray{plan("Quick start", "Opens looking to the right, then shows the ride.", {part(1, 0, first / 2, 60), part(2, 0, second, 0)}, "I can't add music.")}}});
    };
    check(!need("Edit my video")->isEnabled(), "a wish first");
    type("What should the video be?", "A short film of the coast road");
    reveal("Edit my video");
    click("Edit my video");
    need("Stop");
    need("This is your video now");
    check(settled() && project.sectionCount() == 2 && find("I can't add music."), "the edit, and what is missing");
    click("Undo");
    check(settled() && project.sectionCount() == 1 && find("Use Quick start"), "Undo is Undo");

    // Three to compare.
    claude.answer = [&](const Asked&) {
        return said(QJsonObject{{"answer", ""}, {"edits", QJsonArray{plan("The whole ride", "Everything in order, with the view ahead.", {part(1, 0, first, 45), part(2, 0, second, 45)}),
                                                                      plan("Short and quick", "The cliff, the road and the village, a few seconds each.", {part(1, 0, first / 5, 45), part(1, first / 3, first * 0.6, -50), part(2, 0, second / 2, 45)}),
                                                                      plan("The sea first", "Opens with the view over the sea, then goes along the road.", {part(2, 0, second / 2, -72), part(1, 0, first, 45)})}}});
    };
    reveal("Suggest three");
    click("Suggest three");
    need("Use Short and quick");
    QTest::qWait(300);
    check(find("Use The whole ride") && find("Use The sea first") && project.sectionCount() == 1, "three to choose from");
    reach("Use Short and quick");
    check(settled() && project.sectionCount() == 3, "one of them");
    QTest::qWait(400);
    picture("ai-edit");
    reach("Use The whole ride");
    check(settled() && project.sectionCount() == 2, "another");
    reach("Back to my own");
    check(settled() && project.sectionCount() == 1, "back");

    // Search.
    claude.answer = [&](const Asked& a) {
        if (a.body.contains("Describe each")) {
            QJsonArray all;
            for (int i = 1; i <= 20; ++i) all << QJsonObject{{"number", i}, {"text", "A road along the coast"}};
            return said(QJsonObject{{"pictures", all}});
        }
        return said(QJsonObject{{"answer", ""}, {"found", QJsonArray{QJsonObject{{"clip", 1}, {"time", first * 0.4}, {"start", 0}, {"end", first * 0.8}, {"pan", 45}, {"tilt", 0}, {"why", "The road between the cliffs"}},
                                                                     QJsonObject{{"clip", 2}, {"time", second / 2}, {"start", 0}, {"end", second}, {"pan", -72}, {"tilt", 5}, {"why", "The road above the sea, with a railing"}}}}});
    };
    open("Search");
    type("What to look for", "coast road");
    QTest::keyClick(window, Qt::Key_Return);
    need("The road between the cliffs");
    check(until([&] { return !session.sceneSearch.found()[1].toMap()["picture"].toString().isEmpty(); }), "with pictures");
    QTest::qWait(300);
    picture("ai-search");
    reveal("Show it in its clip");
    click("Show it in its clip");
    check(until([&] { return project.previewing() && player.settled() && std::abs(player.view()->yaw() - 45) < 0.1; }), "shows it");
    need("The road between the cliffs");
    reach("Add to timeline");
    check(settled() && !project.previewing(), "adds it");

    // Writing, and on to the Publish screen.
    claude.answer = [&](const Asked&) {
        return said(QJsonObject{{"titles", QJsonArray{"Two days on the coast road", "Riding the coast road with a 360 camera", "The road nobody told me about"}}, {"description", "Two days along the coast by motorbike, all filmed with one camera on the helmet."},
                                {"tags", QJsonArray{"motorbike", "coast road", "360 camera"}}, {"chapters", QJsonArray{}}});
    };
    open("Write");
    type("What is the video about?", "The coast road by motorbike");
    reveal("Write title, description and chapters");
    click("Write title, description and chapters");
    need("Choose a title");
    QTest::qWait(300);
    check(middle(need("Choose a title")).y() < window->height() / 2, QString("what was written comes into sight, not at %1 of %2").arg(middle(need("Choose a title")).y()).arg(window->height()));
    picture("ai-write");
    reach("Riding the coast road with a 360 camera");
    reach("Put these on the Publish screen");
    need("Before you publish");
    QTest::qWait(300);
    check(project.state().publish.title == "Riding the coast road with a 360 camera" && project.state().publish.tags == "motorbike, coast road, 360 camera", "the words are there");
    click("Let AI write these");
    QTest::qWait(400);
    check(find("What is the video about?") && !find("Before you publish"), "and a way to them from there");

    // The voice.
    QByteArray sound;
    if (QFile f(QString::fromLocal8Bit(E360_SPEECH_SOUND)); f.open(QIODevice::ReadOnly)) sound = f.readAll();
    eleven.answer = [&](const Asked& a) {
        return a.path == "/v1/voices" ? Reply{200, R"({"voices":[{"voice_id":"a1","name":"Anna","labels":{"gender":"female","age":"young","accent":"british"},"preview_url":"https://example.com/a.mp3"}]})"} : Reply{200, sound};
    };
    open("Voice");
    click("Connect ElevenLabs…");
    need("Your ElevenLabs key");
    QTest::qWait(300);
    reveal("Connect ElevenLabs");
    type("Your ElevenLabs key", "xi-1");
    click("Connect ElevenLabs");
    need("Forget this key");
    click("Close");
    QTest::qWait(300);
    need("Let Claude write it");
    claude.answer = [](const Asked&) { return said(QJsonObject{{"text", "We set off early, before the heat. The coast road was ours alone."}}); };
    reach("Let Claude write it");  // the timeline leaves the panel little room
    check(until([&] { return !session.writer.running(); }), "words");
    QTest::qWait(200);
    picture("ai-voice");
    project.goTo(0);
    settled();
    reach("Speak from 0:00");
    check(until([&] { return project.state().music.size() == 1; }), "a voice on the timeline");
    need("Music");
    click("Back to the settings of the clip");
    need("What should be said?");

    // Keys, model and cost.
    click("Keys, model and cost");
    need("App settings");
    QTest::qWait(300);
    picture("ai-settings");
    reveal("Balanced (Claude Sonnet)");
    click("Balanced (Claude Sonnet)");
    check(session.ai.model() == 1, "another model");
    click("Close");
    QTest::qWait(300);
    window->resize(window->minimumWidth(), window->minimumHeight());
    QTest::qWait(400);
    for (const char* page : {"Edit", "Search", "Write", "Voice"}) open(page), QTest::qWait(100), fits(window->contentItem(), page);
    picture("small");
    click("Keys, model and cost");
    need("App settings");
    QTest::qWait(300);
    fits(window->contentItem(), "the settings");
    reveal("Forget the key");
    click("Forget the key");
    click("Close");
    QTest::qWait(300);
    open("Edit");
    need("Connect Claude…");
    click("Back to the settings of the clip");
    check(!find("Connect Claude…") && find("Colour"), "closed again");

    check(complaints.isEmpty(), "the window's own files complain:\n" + complaints.join('\n'));
    std::printf("%s\n", failures ? "FAILED" : "OK");
    return failures != 0;
}
