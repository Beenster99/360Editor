// What goes to YouTube beside the video: the rules, chapters on the timeline, templates, and the folder with everything in it.
#include "app/Session.h"

#include <QGuiApplication>
#include <QImage>
#include <QQuickWindow>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>
#include <cstdio>

using namespace e360;

static int failures = 0;
static void check(bool ok, const QString& what) {
    if (ok) return;
    ++failures;
    std::printf("FAIL %s\n", qPrintable(what));
}

static void rules() {
    check(tagList(" #alps, motor bike ,ALPS,,\n360 ") == QStringList({"alps", "motor bike", "360"}), "tags are tidied");
    check(tagLetters({"alps", "motor bike", "360"}) == 4 + 12 + 3 + 2 && tagLetters({}) == 0, "and counted with quotes and commas");
    check(letters(QString::fromUtf8("a\xc3\xa9\xf0\x9f\x8f\x8d")) == 3, "an emoji is one letter");
    check(chapterList({{0, "Start"}, {75.9, "Pass"}}, 600) == "00:00 Start\n01:15 Pass", "chapters: " + chapterList({{0, "Start"}, {75.9, "Pass"}}, 600));
    check(chapterList({{0, "Start"}, {3700, ""}}, 4000) == "0:00:00 Start\n1:01:40", "with hours");
    const std::vector<Chapter> three{{0, "A"}, {10, "B"}, {20, "C"}};
    check(fullDescription({"", " Hello \n", "", ""}, three, 60) == "Hello\n\n00:00 A\n00:10 B\n00:20 C", "chapters go below");
    check(fullDescription({"", "One\n{chapters}\nTwo", "", ""}, three, 60) == "One\n00:00 A\n00:10 B\n00:20 C\nTwo", "or where they are wanted");
    check(fullDescription({"", "One {chapters}", "", ""}, {}, 60) == "One", "or nowhere");

    const Around fine{60, true, true, true, false};
    const auto stops = [&](const Publish& p, const std::vector<Chapter>& c = {}) {
        const auto all = problemsOf(p, c, fine);
        return std::any_of(all.begin(), all.end(), [](const Problem& x) { return x.stops; });
    };
    check(problemsOf({"Alps", "", "", ""}, three, fine).empty(), "nothing wrong");
    check(stops({" ", "", "", ""}), "a title is needed");
    check(!stops({QString(100, 'x'), "", "", ""}) && stops({QString(101, 'x'), "", "", ""}), "of 100 letters");
    check(stops({"a < b", "", "", ""}) && stops({"a", "a > b", "", ""}) && stops({"a", "", "", ""}, {{0, "<"}}), "without < and >");
    check(!stops({"a", QString(5000, 'x'), "", ""}) && stops({"a", QString(5000, 'x'), "", ""}, three), "chapters count in the description");
    check(!stops({"a", "", QString(500, 'x'), ""}) && stops({"a", "", QString(499, 'x') + ",yy", ""}), "500 letters of tags");
    const auto fixes = [&](const std::vector<Chapter>& c, Around a) {
        QStringList out;
        for (const Problem& p : problemsOf({"Alps", "", "", ""}, c, a)) out << p.fix + QString::number(p.at);
        return out.join(' ');
    };
    check(fixes({{0, "A"}, {10, "B"}}, fine) == "-1", "three chapters or none: " + fixes({{0, "A"}, {10, "B"}}, fine));
    check(fixes({{1, "A"}, {15, "B"}, {30, "C"}}, fine) == "chapter0", "the first at the start");
    check(fixes({{0, "A"}, {10, "B"}, {19.9, "C"}, {55, "D"}}, fine) == "join1 join3", "ten seconds each, the last too: " + fixes({{0, "A"}, {10, "B"}, {19.9, "C"}, {55, "D"}}, fine));
    check(fixes({{0, "A"}, {5, "B"}, {20, "C"}, {40, "D"}}, fine) == "join1", "a short first one takes in the second");
    check(fixes({{0, "A"}, {10, ""}, {20, "C"}}, fine) == "chapter1", "each with a name");
    check(fixes({}, {1000, false, false, false, true}) == "thumbnail-1 transcript-1 -1 -1", "what else is missing: " + fixes({}, {1000, false, false, false, true}));

    check(fileNameOf("Day 1: Stelvio? \"Yes\" / no...") == "Day 1 Stelvio Yes no", "a name for the file: " + fileNameOf("Day 1: Stelvio? \"Yes\" / no..."));
    check(!fileNameOf("???").isEmpty() && fileNameOf("CON") != "CON" && fileNameOf("nul.txt") != "nul.txt", "that Windows takes too");
}

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    QGuiApplication app(argc, argv);
    if (argc < 3) return 2;
    app.setOrganizationName("360Editor-test");
    app.setApplicationName(QString("publish-%1").arg(app.applicationPid()));
    const auto forget = qScopeGuard([] { QSettings().clear(); });
    rules();

    Session session;
    Project& project = session.project;
    Publisher& publish = session.publish;
    Exporter& exporter = session.exporter;
    QQuickWindow window;
    window.resize(960, 540);
    SphereView view(window.contentItem());
    view.setSize({960, 540});
    session.player.setView(&view);
    window.show();
    QTemporaryDir dir;
    project.openAsVideo(QUrl::fromLocalFile(QString::fromLocal8Bit(argv[1])));
    const auto settled = [&] { return QTest::qWaitFor([&] { return project.timelineReady() && session.player.settled(); }, 20000); };
    if (!settled()) return std::printf("FAIL no clip\n"), 1;
    project.importClips({QUrl::fromLocalFile(QString::fromLocal8Bit(argv[2]))});
    if (!QTest::qWaitFor([&] { return project.mediaCount() == 2 && project.facts(project.state().media[1].clip).known; }, 20000)) return std::printf("FAIL no facts\n"), 1;
    project.addToTimeline(1);
    if (!settled() || project.sectionCount() != 2) return std::printf("FAIL no second clip\n"), 1;

    // ---- Chapters
    const double first = project.startOfSection(1);
    const auto start = [&](int i) { return project.chapters().value(i).toMap()["start"].toDouble(); };
    project.goTo(first + 1);
    settled();
    check(project.addChapter() == 1 && project.chapters().size() == 2 && start(0) == 0 && std::abs(start(1) - first - 1) < 0.06, "a chapter at the playhead, and one at the start");
    check(project.addChapter() == 1 && project.chapters().size() == 2, "not two in one place");
    project.setChapter(1, {{"name", "Second"}});
    project.moveSection(1, 0);
    settled();
    check(start(0) == 0 && std::abs(start(1) - 1) < 0.06, "it moves with its picture: " + QString::number(start(1)));
    project.undo();
    settled();
    check(std::abs(start(1) - first - 1) < 0.06, "and back");
    project.setChapter(1, {{"start", -5}});
    check(start(1) == 0.5 && start(0) == 0, "never past its neighbour");
    project.setChapter(1, {{"start", first + 1}});
    check(project.cutOut(first * 0.25, first * 0.5) && std::abs(start(1) - (first * 0.75 + 1)) < 0.06, "it follows a cut before it: " + QString::number(start(1)));
    settled();
    project.undo();
    settled();
    check(project.cutOut(first + 0.8, first + 1.4) && std::abs(start(1) - first - 0.8) < 0.06, "and begins after one that took its start");
    settled();
    project.undo();
    settled();

    // ---- Details, in the project
    publish.setTitle("Alps: day 1");
    publish.setDescription("Hello");
    publish.setTags("alps, motor bike");
    publish.setPlaylist("Tours");
    const QString file = dir.filePath("a.360project");
    check(project.saveAs(QUrl::fromLocalFile(file)), "saves");
    QString error;
    const auto back = loadProject(file, error);
    check(back && back->publish == project.state().publish && back->chapters == project.state().chapters, "everything is kept in the project");
    publish.saveTemplate("Tour");
    publish.setTitle("");
    publish.setDescription("Other");
    publish.useTemplate(0);
    check(publish.title() == "Alps: day 1" && publish.description() == "Hello", "a template fills in the details");
    publish.setTitle("Alps: day 2");
    publish.useTemplate(0);
    check(publish.title() == "Alps: day 2", "but leaves a title alone");
    publish.saveTemplate("tour");
    check(publish.templates() == QStringList("tour"), "one of the same name is replaced");
    publish.removeTemplate(0);
    check(publish.templates().isEmpty(), "and forgotten");

    // All at once, as one step to undo.
    const auto before = project.state();
    project.setPublish({"New", "Words", "tag", ""}, {{2, "B"}, {0, "A"}, {1e6, "C"}});
    check(publish.title() == "New" && start(1) == 2 && start(2) == project.timelineLength(), "everything can be set together");
    project.undo();
    check(project.state().publish == before.publish && project.state().chapters == before.chapters, "and undone together");

    // ---- The folder
    session.thumbnail.setActive(true);
    session.thumbnail.addWords();
    session.thumbnail.setActive(false);
    check(publish.hasThumbnail(), "a thumbnail");
    project.setSetting("words.said", QString::fromStdString(pack({{0.1, 0.5, "Hello"}, {0.6, 1.0, "there."}})));
    check(publish.hasCaptions(), "captions");
    check(publish.ready(), "nothing in the way");
    publish.setPlace(QUrl::fromLocalFile(dir.path()));
    exporter.setCodec(VideoCodec::H264);
    exporter.setEncoder("mpeg4");
    check(publish.makeFolder().isEmpty(), "only with the settings for YouTube");
    exporter.setYoutube(true);
    exporter.setSize(2);
    const auto make = [&] {
        bool ended = false, ok = false;
        const auto link = QObject::connect(&exporter, &Exporter::finished, [&](bool good) { ended = true; ok = good; });
        const QUrl folder = publish.makeFolder();
        check(QTest::qWaitFor([&] { return ended; }, 120000) && ok, "makes it: " + exporter.error());
        QObject::disconnect(link);
        return QDir(folder.toLocalFile());
    };
    const QDir made = make();
    check(made.dirName() == "Alps day 2" && made.entryList(QDir::Files, QDir::Name) == QStringList({"Alps day 2.mp4", "captions.srt", "details.txt", "thumbnail.jpg"}), "with everything in it: " + made.dirName() + ": " + made.entryList(QDir::Files).join(' '));
    check(exporter.warning().isEmpty(), exporter.warning());
    check(QImage(made.filePath("thumbnail.jpg")).size() == ThumbnailMaker::kSaved, "the thumbnail at full size");
    QFile details(made.filePath("details.txt")), captions(made.filePath("captions.srt"));
    check(details.open(QIODevice::ReadOnly) && captions.open(QIODevice::ReadOnly), "the texts open");
    const QString text = QString::fromUtf8(details.readAll()).remove('\r');
    check(text.contains("Alps: day 2\n") && text.contains("Hello\n\n00:00 Start\n") && text.contains("alps, motor bike\n") && text.contains("Tours\n"), "the details: " + text);
    check(captions.readAll().contains("Hello there."), "the captions");
    check(make().dirName() == "Alps day 2 2", "another one gets a name of its own");

    // Uploading makes the same folder. Nobody is signed in here, so it waits.
    {
        bool ended = false;
        const auto link = QObject::connect(&exporter, &Exporter::finished, [&] { ended = true; });
        const QDir folder(publish.upload("unlisted", {}, false).toLocalFile());
        const auto state = [&] { return session.uploader.uploads().value(0).toMap()["state"].toString(); };
        check(state() == "making", "the upload waits for its video: " + state());
        check(QTest::qWaitFor([&] { return ended; }, 120000) && state() == "waiting" && QFile::exists(folder.filePath("Alps day 2.mp4")), "and is ready when it is made: " + state());
        QObject::disconnect(link);
        session.uploader.remove(0);
    }

    std::printf(failures ? "FAILED\n" : "ok\n");
    return failures ? 1 : 0;
}
