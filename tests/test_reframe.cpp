// Suggested camera moves: following who is there from look to look, choosing shots, the real model on a photo, and all of it
// as the person uses it.
#include "reframe/AutoReframe.h"

#include <QGuiApplication>
#include <QImage>
#include <QQuickWindow>
#include <QTest>
#include <cmath>
#include <cstdio>
#include <random>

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

static std::vector<Subject> ride() {
    // The rider behind, a friend who overtakes on the right, a car that flashes by, and a walker seen for a while.
    Lookout lookout;
    std::mt19937 dice(2);
    const auto shake = [&] { return double(dice() % 100) / 50 - 1; };
    for (double t = 0; t <= 60; t += Lookout::kEvery) {
        std::vector<Seen> seen{{Kind::Person, to(180 + 2 * shake(), 5 + shake()), 45, 0.9}};
        if (t >= 10 && t <= 25 && std::abs(t - 15) > 0.3) seen.push_back({t < 12 ? Kind::Person : Kind::Rider, to(150 - 6 * (t - 10) + shake()), 18, 0.8});
        if (t >= 30 && t < 31.4) seen.push_back({Kind::Vehicle, to(-20 - 60 * (t - 30)), 15, 0.9});
        if (t >= 40 && t <= 50) seen.push_back({Kind::Person, to(-40 - 5 * (t - 40)), 10, 0.7});
        std::reverse(seen.begin(), seen.end());
        lookout.add(t, seen);
    }
    return lookout.subjects();
}

static void choosing() {
    const auto subjects = ride();
    check(subjects.size() == 3, QString("%1 subjects").arg(subjects.size()));
    if (subjects.size() != 3) return;
    const int me = carrier(subjects, 0, 60);
    check(me >= 0 && std::abs(subjects[size_t(me)].points[0].size - 45) < 1, "knows the rider");
    int friendly = -1, walker = -1;
    for (int i = 0; i < 3; ++i)
        if (i != me) (subjects[size_t(i)].kind == Kind::Rider ? friendly : walker) = i;
    check(friendly >= 0 && walker >= 0 && subjects[size_t(friendly)].end() == 25, "the friend is one subject, also after a look that missed them");
    check(carrier({subjects[size_t(friendly)]}, 0, 60) == -1, "someone who moves is not the rider");

    Taste taste;
    const auto usual = chooseShots(subjects, me, 0, 60, taste);
    const auto has = [](const std::vector<Choice>& all, int who) { return std::any_of(all.begin(), all.end(), [&](const Choice& c) { return c.subject == who; }); };
    check(has(usual, friendly) && has(usual, walker) && has(usual, Choice::kAhead), "looks at the friend, the walker and ahead");
    for (const Choice& c : usual) std::printf("%.1f:%s ", c.start, c.subject == me ? "me" : c.subject == friendly ? "friend" : c.subject == walker ? "walker" : "ahead");
    std::printf("\n");
    taste.carrier = false;
    check(!has(chooseShots(subjects, me, 0, 60, taste), me), "leaves the rider out");
    taste.kinds[size_t(Kind::Person)] = false;
    check(!has(chooseShots(subjects, me, 0, 60, taste), walker), "leaves people out");
    check(chooseShots({}, -1, 5, 60, taste) == std::vector<Choice>{{Choice::kAhead, 5}}, "nobody there, nothing to do");
    size_t last = 0;
    for (double lively : {0.0, 0.5, 1.0}) {
        taste = {};
        taste.lively = lively;
        const auto shots = chooseShots(subjects, me, 0, 60, taste);
        check(shots.size() >= last, "livelier means more shots");
        last = shots.size();
        for (size_t i = 0; i + 1 < shots.size(); ++i) {
            check(shots[i + 1].start - shots[i].start >= taste.shortest - 1e-6, "no shot is too short");
            check(shots[i].subject != shots[i + 1].subject, "each shot is another one");
            const int s = shots[i].subject;
            if (s >= 0) check(shots[i].start >= subjects[size_t(s)].start() - 0.01 && shots[i + 1].start <= subjects[size_t(s)].end() + 1.01, "only while they are there");
            if (s >= 0) check(shots[i + 1].start - shots[i].start <= taste.longest + 0.51, "not for too long");
        }
    }
}

static void finding(const std::filesystem::path& folder) {
    std::string error;
    check(!ThingFinder::load("nowhere", false, error) && !error.empty(), "says that the files are missing");
    check(ThingFinder::sameAnswer({1, -4, 2}, {1.001f, -4, 2}), "a card may round a little");
    check(!ThingFinder::sameAnswer({1, -4, 2}, {1, -2, 2}), "a card with wrong numbers is found out");
    check(!ThingFinder::sameAnswer({1, -4, 2}, {1, NAN, 2}), "a card that gives no numbers is found out");
    const auto finder = ThingFinder::load(folder, false, error);
    check(finder != nullptr, QString::fromStdString(error));
    const QImage photo = QImage(E360_STREET_PHOTO).convertToFormat(QImage::Format_RGB888);
    check(photo.width() == ThingFinder::kPicture && photo.height() == ThingFinder::kPicture, "the photo");
    if (!finder || photo.isNull()) return;
    std::vector<uint8_t> rgb;
    for (int y = 0; y < photo.height(); ++y) rgb.insert(rgb.end(), photo.constScanLine(y), photo.constScanLine(y) + photo.width() * 3);
    const auto things = finder->find(rgb.data());
    int left = 0, right = 0, other = 0;
    for (const Thing& t : things) {
        const float middle = (t.box[0] + t.box[2]) / 2, wide = t.box[2] - t.box[0];
        if (t.kind != Kind::Vehicle) ++other;
        else if (middle < 0.25f && wide > 0.2f) ++left;
        else if (middle > 0.65f && middle < 0.85f && wide > 0.12f) ++right;
    }
    std::printf("%zu things in the street\n", things.size());
    check(left >= 1 && right >= 1 && other == 0, QString("the cars on both sides: %1, %2, %3").arg(left).arg(right).arg(other));
}

static void wholeThing(const QString& clip, const std::filesystem::path& folder) {
    QQuickWindow window;
    window.resize(800, 450);
    auto* view = new SphereView(window.contentItem());
    view->setSize({800, 450});
    window.show();
    check(QTest::qWaitForWindowExposed(&window), "window");
    Player player;
    player.setView(view);
    Project project(&player);
    VoiceSwitch voice(&player, &project);
    AutoReframe reframe(&player, &project, &voice);
    reframe.setModelFolder(folder);
    reframe.useProcessor(true);
    project.openAsVideo(QUrl::fromLocalFile(clip));
    check(QTest::qWaitFor([&] { return reframe.ready() && view->shown(); }, 20000), "clip opens");
    if (!reframe.ready()) return;
    project.setTrimEnd(1.2);
    reframe.suggest();
    check(reframe.running(), "looks");
    reframe.stop();
    check(QTest::qWaitFor([&] { return !reframe.running(); }, 60000) && project.keyCount() == 0 && !reframe.looked(), "stops without a trace");
    reframe.suggest();
    check(QTest::qWaitFor([&] { return !reframe.running(); }, 60000) && !reframe.failed(), "looks through the clip: " + reframe.message());
    check(reframe.looked() && project.keyCount() > 0 && !reframe.message().isEmpty(), "makes keyframes");
    project.undo();
    check(project.keyCount() == 0 && reframe.message().isEmpty() && reframe.looked(), "one undo takes them back, and there is no need to look again");
    project.clearTrim();
    check(!reframe.looked(), "a longer part has to be looked through");
}

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    QGuiApplication app(argc, argv);
    if (argc < 5) return 2;
    choosing();
    finding(argv[4]);
    wholeThing(argv[1], argv[4]);
    std::printf("%s\n", failures ? "FAILED" : "OK");
    return failures != 0;
}
