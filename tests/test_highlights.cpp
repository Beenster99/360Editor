// Finding highlights: reading the motion, choosing moments, and all of it as the person uses it, with the real models.
#include "highlights/Highlights.h"

#include <QDir>
#include <QGuiApplication>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTest>
#include <cmath>
#include <cstdio>

using namespace e360;

static int failures = 0;
static void check(bool ok, const QString& what) {
    if (ok) return;
    ++failures;
    std::printf("FAIL %s\n", qPrintable(what));
}

static Direction to(double yaw, double pitch = 0) {
    const double y = yaw * M_PI / 180, p = pitch * M_PI / 180;
    return {std::sin(y) * std::cos(p), std::cos(y) * std::cos(p), std::sin(p)};
}
static double turned(double a, double b) { return std::abs(std::remainder(a - b, 360.0)); }

// Two minutes of riding: a bend at 20 s, taken leaning, and a quick look over the shoulder at 60 s.
static std::shared_ptr<const Stabilizer> ride() {
    std::vector<double> times;
    std::vector<Stabilizer::Attitude> attitudes;
    for (int i = 0; i <= 3600; ++i) {
        const double t = i / 30.0, bend = std::clamp((t - 20) / 5, 0.0, 1.0), look = std::clamp((t - 60) / 1.5, 0.0, 1.0);
        const double heading = -(100 * bend + 70 * std::sin(look * M_PI)) * M_PI / 180, lean = 28 * std::sin(bend * M_PI) * M_PI / 180;
        times.push_back(t);
        const double a = std::cos(heading / 2), b = std::sin(heading / 2), c = std::cos(lean / 2), d = std::sin(lean / 2);
        attitudes.push_back({a * c, b * d, a * d, b * c});  // heading about up, then lean about forwards
    }
    return Stabilizer::fromAttitudes(times, attitudes);
}

static Evidence day() {
    Evidence e;
    e.duration = 120;
    readMotion(*ride(), e);
    e.heard.assign(1200, 0);
    e.loud.assign(1200, -40.f);
    for (int i = 780; i < 830; ++i) e.heard[size_t(i)] = 220, e.loud[size_t(i)] = -25;  // five seconds of talk from 78 s
    for (int i = 1000; i < 1006; ++i) e.loud[size_t(i)] = -8;                          // a horn at 100 s
    e.scenery.assign(241, 0.01f);
    Subject friendly{Kind::Rider, {}, {}};
    for (double t = 40; t <= 46; t += 0.5) friendly.points.push_back({t, to(170 - 25 * (t - 40)), 25}), friendly.sure.push_back(0.9);
    e.company = {friendly};
    return e;
}

static void motion() {
    Evidence e;
    e.duration = 120;
    readMotion(*ride(), e);
    check(e.turning.size() == 241 && e.leaning.size() == 241, "a number for each half second");
    check(std::abs(e.turning[45] - 20) < 4, QString("turning right at 20 degrees a second, not %1").arg(e.turning[45]));
    check(e.leaning[45] > 20 && e.leaning[100] < 2, QString("leaning %1, then %2").arg(e.leaning[45]).arg(e.leaning[100]));
    check(std::abs(e.turning[121]) < 8, QString("a look over the shoulder is no bend: %1").arg(e.turning[121]));
}

static void fixtures() {
    std::vector<std::vector<Seen>> looks;
    for (int i = 0; i < 40; ++i) {
        looks.push_back({{Kind::Person, to(180 + i % 3), 45, 0.9}});
        if (i >= 10 && i < 14) looks.back().push_back({Kind::Rider, to(150 - 30 * (i - 10)), 25, 0.9});
    }
    const auto left = withoutFixtures(looks, looks);
    int seen = 0;
    for (const auto& l : left) seen += int(l.size());
    check(seen == 4 && left[10].size() == 1 && left[10][0].kind == Kind::Rider, "the rider goes, the friend stays");
    Lookout company(2);
    std::vector<double> times;
    for (size_t i = 0; i < left.size(); ++i) times.push_back(double(i) * 2), company.add(times.back(), left[i]);
    const auto more = timesBetween(times, company.subjects(0), 4);
    check(more.size() == 15 && std::abs(more.front() - 18.5) < 1e-9 && std::abs(more.back() - 27.5) < 1e-9, QString("%1 more looks, from before they came until after they went").arg(more.size()));
}

static void choosing() {
    const Evidence e = day();
    const std::vector<const Evidence*> one{&e};
    MomentTaste taste;
    taste.together = 24;
    const auto usual = pickMoments(one, taste);
    const char* names[] = {"bend", "company", "speech", "sound", "scenery"};
    for (const Moment& m : usual) std::printf("%.1f-%.1f %s %.2f\n", m.start, m.end, names[int(m.why)], m.worth);
    const auto has = [](const std::vector<Moment>& all, Reason why, double at) {
        return std::any_of(all.begin(), all.end(), [&](const Moment& m) { return m.why == why && m.start <= at && m.end >= at; });
    };
    check(usual.size() == 4 && has(usual, Reason::Bends, 22.5) && has(usual, Reason::Company, 43) && has(usual, Reason::Speech, 80) && has(usual, Reason::Sound, 100.3), "one of each");
    for (const Moment& m : usual) {
        if (m.why == Reason::Speech) check(m.start <= 78 && m.end >= 83, "nobody is cut off");
        if (m.why == Reason::Company) check(m.company == 0, "knows who it is about");
    }
    for (int r = 0; r < kReasonCount; ++r) {
        MomentTaste without = taste;
        without.on[size_t(r)] = false;
        const auto left = pickMoments(one, without);
        check(std::none_of(left.begin(), left.end(), [&](const Moment& m) { return int(m.why) == r; }), QString("%1 can be left out").arg(names[r]));
    }
    double last = 0;
    for (const double together : {10.0, 20.0, 60.0, 300.0}) {
        taste.together = together;
        const auto some = pickMoments({&e, &e}, taste);
        double sum = 0;
        for (size_t i = 0; i < some.size(); ++i) {
            sum += some[i].end - some[i].start;
            check(some[i].end > some[i].start && some[i].start >= 0 && some[i].end <= e.duration, "inside the clip");
            if (i) check(some[i].clip > some[i - 1].clip || some[i].start >= some[i - 1].end, "in order, without overlap");
        }
        check(sum >= last && sum < together + 12, QString("%1 s asked for, %2 s chosen").arg(together).arg(sum));
        last = sum;
    }
    Evidence dull;
    dull.duration = 60;
    check(pickMoments({&dull}, taste).empty(), "nothing where nothing happens");
    check(pickMoments({}, taste).empty(), "no clips, no moments");
    dull.duration = 0.3;
    pickMoments({&dull}, taste);
    // The surroundings change at 60 s: show what is new, not what was.
    dull.duration = 120;
    dull.scenery.assign(241, 0.01f);
    for (int k = 104; k <= 136; ++k) dull.scenery[size_t(k)] = float(0.3 * (1 - std::abs(k - 120) / 17.0));
    taste.together = 6;
    const auto change = pickMoments({&dull}, taste);
    check(change.size() == 1 && change[0].start < 60 && change[0].end > 62.5, "new scenery is shown after it changed");

    const auto back = unpackEvidence(packEvidence(e));
    check(back && back->company.size() == 1 && back->company[0].points.size() == e.company[0].points.size() && back->turning == e.turning && back->heard == e.heard && back->loud == e.loud, "kept and read back");
    check(!unpackEvidence(packEvidence(e).chopped(9)) && !unpackEvidence("nonsense"), "a damaged file is not used");
}

static void wholeThing(const QString& clip, const QString& other, const std::filesystem::path& folder) {
    QQuickWindow window;
    window.resize(800, 450);
    auto* view = new SphereView(window.contentItem());
    view->setSize({800, 450});
    window.show();
    check(QTest::qWaitForWindowExposed(&window), "window");
    QTemporaryDir kept;
    Player player;
    player.setView(view);
    Project project(&player);
    auto highlights = std::make_unique<Highlights>(&player, &project);
    const auto prepare = [&] {
        highlights->setModelFolder(folder);
        highlights->useProcessor(true);
        highlights->keepIn(kept.path());
    };
    prepare();
    check(!highlights->ready(), "nothing to look through yet");
    project.openAll({QUrl::fromLocalFile(clip), QUrl::fromLocalFile(other)});
    check(QTest::qWaitFor([&] { return project.mediaCount() == 2 && project.media()[1].toMap()["length"].toDouble() > 0 && player.loaded() && !player.loading() && highlights->ready(); }, 20000), "clips open");
    if (!highlights->ready()) return;
    const auto done = [&] { return QTest::qWaitFor([&] { return !highlights->running(); }, 60000); };
    highlights->find();
    check(highlights->running(), "looks");
    highlights->stop();
    check(done() && !highlights->failed(), "stops");
    highlights->set("each", 2.0);
    highlights->set("together", 60.0);
    highlights->find();
    check(done() && !highlights->failed() && highlights->looked(), "looks through both: " + highlights->message());
    // The second clip turns and shakes all the time, so there are bends in it. What else is found depends on the models.
    const auto moments = highlights->moments();
    std::printf("%lld moments\n", static_cast<long long>(moments.size()));
    check(!moments.isEmpty() && QDir(kept.path()).entryList({"*.seen"}).size() == 2, "moments, and a file for each clip");
    if (moments.isEmpty()) return;
    check(QTest::qWaitFor([&] { const auto all = highlights->moments(); return std::all_of(all.begin(), all.end(), [](const QVariant& m) { return m.toMap()["picture"].toString().startsWith("data:image/png"); }); }, 20000), "each has a picture");
    check(highlights->chosen() == 0 && highlights->seconds() == 0, "none is chosen at first");
    const int whole = project.sectionCount();
    highlights->add();
    check(project.sectionCount() == whole, "and nothing is added then");
    highlights->toggle(0);
    highlights->set("together", 62.0);
    check(highlights->chosen() == 1 && highlights->moments()[0].toMap()["on"].toBool(), "one that was chosen stays so when they are chosen again");
    highlights->chooseAll(true);
    const double sum = highlights->seconds();
    highlights->toggle(0);
    check(highlights->chosen() == int(moments.size()) - 1 && highlights->seconds() < sum, "one left out");
    highlights->set("together", 65.0);
    check(highlights->chosen() == highlights->count() - 1, "it stays out when the choice is made again");
    highlights->toggle(0);

    const QVariantMap first = moments[0].toMap();
    highlights->show(0);
    check(project.previewing() && project.here().clip == first["clip"].toString() && std::abs(project.trimStart() - first["start"].toDouble()) < 0.05 && std::abs(project.trimEnd() - first["end"].toDouble()) < 0.05, "shows it marked in its clip");
    check(QTest::qWaitFor([&] { return !player.loading() && std::abs(player.position() - first["start"].toDouble()) < 0.1; }, 10000), "and goes there");
    const int had = project.sectionCount(), chosen = highlights->chosen();
    const double together = highlights->seconds();
    highlights->add();
    check(!project.previewing() && project.sectionCount() == had + chosen && project.sectionIndex() == had, "on the timeline");
    const auto now = highlights->moments();
    check(highlights->chosen() == 0 && std::all_of(now.begin(), now.end(), [](const QVariant& m) { return m.toMap()["used"].toBool(); }), "the next ones don't bring them along, and they say where they are");
    check(std::abs(project.timelineLength() - together) < 0.2, QString("%1 s of them").arg(project.timelineLength()));
    QTest::qWaitFor([&] { return !player.loading(); }, 10000);
    project.undo();
    check(project.sectionCount() == had, "one undo takes them all off");

    // A second run of the program knows them already.
    highlights = std::make_unique<Highlights>(&player, &project);
    prepare();
    highlights->setModelFolder("nowhere");
    highlights->find();
    check(done() && highlights->looked() && !highlights->failed() && highlights->count() > 0, "no need to look twice");
}

// The view turns to whoever a moment is about. Uses what was kept, so that it is known who that is.
static void company(const QString& clip, const std::filesystem::path& folder) {
    Player player;
    QTemporaryDir kept;
    Project project(&player);
    Highlights highlights(&player, &project);
    highlights.setModelFolder(folder);
    highlights.useProcessor(true);
    highlights.keepIn(kept.path());
    project.openAsVideo(QUrl::fromLocalFile(clip));
    check(QTest::qWaitFor([&] { return player.loaded() && !player.loading() && highlights.ready(); }, 20000), "clip opens");
    highlights.find();
    check(QTest::qWaitFor([&] { return !highlights.running(); }, 60000), "looked through");
    const auto files = QDir(kept.path()).entryInfoList({"*.seen"});
    check(files.size() == 1, "one file");
    if (files.size() != 1) return;
    QFile file(files[0].filePath());
    check(file.open(QIODevice::ReadOnly), "opens");
    auto seen = unpackEvidence(file.readAll());
    file.close();
    check(seen.has_value(), "can be read");
    if (!seen) return;
    Subject friendly{Kind::Rider, {}, {}};
    for (double t = 0; t <= seen->duration; t += 0.5) friendly.points.push_back({t, to(120), 25}), friendly.sure.push_back(0.9);
    seen->company = {friendly};
    check(file.open(QIODevice::WriteOnly) && file.write(packEvidence(*seen)) > 0, "written");
    file.close();
    Highlights again(&player, &project);
    again.keepIn(kept.path());
    for (const char* name : {"bends", "speech", "sound", "scenery"}) again.set(name, false);
    again.find();
    check(QTest::qWaitFor([&] { return !again.running(); }, 20000) && again.count() == 1, QString("%1 moments").arg(again.count()));
    if (!again.count()) return;
    check(again.moments()[0].toMap()["why"].toString() == "A motorbike or bicycle", "says what it is");
    again.set("turn", false);
    again.chooseAll(true);
    again.add();
    check(project.state().sections.back().track == project.state().media[0].track, "the view can stay as it is");
    check(project.sectionCount() == 1, "the whole clip makes room for its best part");
    project.undo();
    project.goTo(1);
    project.setTrimStart(0.5);
    again.set("turn", true);
    again.chooseAll(true);
    check(again.sectionOf(0) && !again.sectionOf(0)->track.keys.empty() && !again.sectionOf(1), "it can be seen before");
    again.add();
    check(project.sectionCount() == 2, "one that was worked on stays");
    const auto& track = project.state().sections.back().track;
    check(!track.keys.empty() && turned(track.at(1).yaw, 120) < 3, QString("the view is on them, at %1 degrees").arg(track.at(1).yaw));
    project.undo();
    // The person's own moves are left alone.
    project.lookAt(0);
    QTest::qWaitFor([&] { return !player.loading(); }, 10000);
    CameraTrack own;
    own.insert({1, {-70, 0, 0, 60, 0}});
    project.setTrack(own);
    check(project.keyCount() == 1, "a keyframe of their own");
    again.chooseAll(true);
    again.add();
    check(project.state().sections.back().track == project.state().media[0].track, "their own keyframes stay");
}

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    QGuiApplication app(argc, argv);
    if (argc < 5) return 2;
    motion();
    fixtures();
    choosing();
    wholeThing(argv[1], argv[2], argv[4]);
    company(argv[1], argv[4]);
    std::printf("%s\n", failures ? "FAILED" : "OK");
    return failures != 0;
}
