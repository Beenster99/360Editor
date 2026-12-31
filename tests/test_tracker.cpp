// Tracks the ball in the clip made by `make_test_osv.py --subject`, with the real model on the processor.
// The ball crosses from one lens to the other, passes a similar ball and goes behind a post.
#include "render/ViewUniforms.h"
#include "track/SubjectTracker.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>

using namespace e360;

static int failures = 0;
static void check(bool ok, const char* what) {
    if (ok) return;
    ++failures;
    std::printf("FAIL %s\n", what);
}

struct Truth { double time; Direction at; int hidden; };

static void testWindow() {
    SphereWindow w;
    w.fov = 70;
    w.bodyFromWindow = poseMatrix({130, 40, 25});
    for (double x : {0.1, 0.5, 0.8})
        for (double y : {0.2, 0.5, 0.9}) {
            const auto p = w.pointOf(w.at(x, y));
            check(p && std::abs((*p)[0] - x) < 1e-9 && std::abs((*p)[1] - y) < 1e-9, "window points come back");
        }
    check(!w.pointOf(unrotate(kNoRotation, rotate(w.bodyFromWindow, {0, -1, 0}))), "nothing behind the window");
}

int main(int argc, char** argv) {
    testWindow();
    if (argc < 5) {
        std::printf("usage: test_tracker any any <subject clip> <model folder>\n");
        return 2;
    }
    const std::string path = argv[3];
    std::string error;
    ReaderOptions options;
    auto reader = ClipReader::open(path, options, error);
    std::vector<Truth> truth;
    std::ifstream in(path + ".txt");
    for (Truth t; in >> t.time >> t.at[0] >> t.at[1] >> t.at[2] >> t.hidden;) truth.push_back(t);
    auto model = SubjectModel::load(argv[4], argc > 5 && std::string(argv[5]) == "card", error);
    if (!reader || truth.empty() || !model) {
        std::printf("FAIL cannot start: %s\n", error.c_str());
        return 1;
    }
    {
        SubjectModel::Look a;
        for (auto& m : a.mask) m.assign(100, -1.f);
        std::fill_n(a.mask[1].begin(), 40, 1.f);
        a.quality = {0.2f, 0.9f, 0.3f}, a.present = 5;
        auto b = a;
        b.mask[1][0] = -1, b.quality[0] = 0.8f;
        check(SubjectModel::sameSubject(a, b), "a card may round a little");
        b.mask[1][1] = b.mask[1][2] = -1;
        check(!SubjectModel::sameSubject(a, b), "a card with another outline is found out");
        b = a, b.quality[1] = NAN;
        check(!SubjectModel::sameSubject(a, b), "a card that gives no numbers is found out");
    }
    std::string motionError;
    const auto motion = Stabilizer::load(path, reader->info().sphere->camera, motionError);
    check(motion != nullptr, "motion data");
    const auto clip = std::make_shared<ClipInfo>(reader->info());
    SubjectTracker tracker(*model, clip, motion);

    const auto degrees = [](double r) { return r * 57.29578; };
    size_t i = 0;
    int missed = 0, ghosts = 0, seen = 0;
    double worst = 0, sum = 0;
    const auto begin = std::chrono::steady_clock::now();
    while (auto frame = reader->next()) {
        if (i >= truth.size()) break;
        const Truth& t = truth[i];
        check(std::abs(frame->time - t.time) < 0.01, "frame times");
        const Sighting s = i == 0 ? tracker.start(*frame, {t.at}) : tracker.next(*frame);
        const double off = degrees(angleBetween(s.body, t.at));
        if (i % 5 == 0 || off > 3)
            std::printf("%.1f s: %s, %.2f degrees off, %.1f across%s\n", s.time, s.seen ? "seen" : "hidden", off, s.size, t.hidden ? " (behind the post)" : "");
        if (i == 0) check(s.seen && std::abs(s.size - 16) < 2, "picks out the whole ball");
        if (!t.hidden) {
            s.seen ? ++seen : ++missed;
            if (s.seen) { worst = std::max(worst, off); sum += off; }
        } else if (s.seen && off > 9) ++ghosts;
        ++i;
    }
    const double each = std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count() / double(std::max<size_t>(1, i));
    std::printf("%s: %zu frames, %.2f s each. Seen %d, missed %d, wrong while hidden %d. Off by %.2f degrees on average, %.2f at worst\n",
                model->device().c_str(), i, each, seen, missed, ghosts, sum / std::max(1, seen), worst);
    check(i > 40, "reads the clip");
    check(missed <= 2, "keeps the ball in sight");
    check(ghosts == 0, "follows nothing else while the ball is hidden");
    check(seen > 0 && worst < 2, "stays on the ball");
    check(!tracker.lost(), "finds the ball again");
    std::printf("%s\n", failures ? "FAILED" : "OK");
    return failures != 0;
}
