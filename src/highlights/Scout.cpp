#include "highlights/Scout.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace e360 {
namespace {

constexpr double kDeg = std::numbers::pi / 180;
constexpr double kEvery = 2, kEverySlow = 5;  // seconds between looks, with a graphics card and without
constexpr double kFine = 0.5;                 // and where someone is on the move
constexpr double kLeastSeen = 1.4;
constexpr double kSoundShare = 0.1, kFirstShare = 0.7;  // of the time it all takes, roughly

// What the surroundings look like, in a few broad strokes: colours of 4 x 4 fields in each of four directions.
constexpr int kFields = 4, kSketch = 32;
using Sketch = std::vector<float>;

Sketch sketch(const ClipInfo& clip, const FrameSet& frames, const Rotation& level) {
    Sketch out;
    std::vector<uint8_t> rgb;
    const bool round = clip.projection != Projection::Flat;
    for (int side = 0; side < (round ? 4 : 1); ++side) {
        SphereWindow window;
        window.fov = 90;
        const auto m = poseMatrix({side * 90.0, 10});
        window.bodyFromWindow = compose(level, {m[0], m[1], m[2], m[3], m[4], m[5], m[6], m[7], m[8]});
        if (!(round ? drawWindow(clip, frames, window, kSketch, rgb) : drawSmall(clip, frames, kNoRotation, 90, kSketch, rgb))) return {};
        std::array<float, kFields * kFields * 3> sum{};
        for (size_t i = 0; i < size_t(kSketch * kSketch); ++i) {
            const size_t x = i % kSketch * kFields / kSketch, y = i / kSketch * kFields / kSketch;
            for (size_t c = 0; c < 3; ++c) sum[(y * kFields + x) * 3 + c] += rgb[i * 3 + c];
        }
        for (float v : sum) out.push_back(v * kFields * kFields / (255.f * kSketch * kSketch));
    }
    return out;
}

// How the seconds after each look differ from those before it.
std::vector<float> changes(const std::vector<double>& times, const std::vector<Sketch>& sketches, double duration) {
    constexpr double kReach = 8;
    std::vector<float> out(size_t(duration / kMomentStep) + 1, 0.f);
    if (sketches.size() < 4) return out;
    const size_t n = sketches.front().size();
    for (size_t k = 0; k < out.size(); ++k) {
        const double t = double(k) * kMomentStep;
        std::vector<double> before(n), after(n);
        int early = 0, late = 0;
        const auto first = size_t(std::lower_bound(times.begin(), times.end(), t - kReach) - times.begin());
        for (size_t i = first; i < times.size() && times[i] <= t + kReach; ++i) {
            const bool past = times[i] < t;
            ++(past ? early : late);
            for (size_t c = 0; c < n; ++c) (past ? before : after)[c] += sketches[i][c];
        }
        if (!early || !late) continue;
        double sum = 0;
        for (size_t c = 0; c < n; ++c) sum += std::abs(before[c] / early - after[c] / late);
        out[k] = float(sum / double(n));
    }
    return out;
}

// Someone in an ordinary video: there is no round-the-corner, so where they are only counts within the picture.
std::vector<Seen> lookFlat(ThingFinder& finder, const ClipInfo& clip, const FrameSet& frames) {
    std::vector<uint8_t> rgb;
    std::vector<Seen> out;
    if (!drawSmall(clip, frames, kNoRotation, 90, ThingFinder::kPicture, rgb)) return out;
    SphereWindow window;
    window.fov = 75;
    for (const Thing& t : finder.find(rgb.data())) {
        const auto& b = t.box;
        out.push_back({t.kind, window.at((b[0] + b[2]) / 2, (b[1] + b[3]) / 2), 75.0 * std::max(b[2] - b[0], b[3] - b[1]), t.sure});
    }
    return out;
}

}  // namespace

void readMotion(const Stabilizer& motion, Evidence& out) {
    constexpr double kStep = 0.1;
    const int count = int(out.duration / kStep) + 1;
    std::vector<double> heading(static_cast<size_t>(count));
    std::vector<Direction> up(static_cast<size_t>(count));
    for (int i = 0; i < count; ++i) {
        const double t = i * kStep;
        const Rotation level = motion.bodyFromView(t, {false, true, false, 0}), start = motion.bodyFromView(t, {false, true, true, 0});
        // Where the way the clip started is, seen from the way the camera faces now.
        const Direction ahead = unrotate(level, rotate(start, {0, 1, 0}));
        const double now = -std::atan2(ahead[0], ahead[1]) / kDeg;
        heading[size_t(i)] = i ? heading[size_t(i - 1)] + std::remainder(now - heading[size_t(i - 1)], 360) : now;
        up[size_t(i)] = rotate(level, {0, 0, 1});
    }
    // Sums, so that the middle of any stretch is quick to find.
    std::vector<Direction> sums(up.size() + 1, Direction{0, 0, 0});
    for (size_t i = 0; i < up.size(); ++i)
        for (size_t c = 0; c < 3; ++c) sums[i + 1][c] = sums[i][c] + up[i][c];
    const auto mean = [&](int from, int to) {
        const auto a = size_t(std::clamp(from, 0, count - 1)), b = size_t(std::clamp(to, 1, count));
        Direction d{};
        double n = 0;
        for (size_t c = 0; c < 3; ++c) d[c] = sums[std::max(a + 1, b)][c] - sums[a][c], n += d[c] * d[c];
        for (double& v : d) v /= std::sqrt(std::max(n, 1e-12));
        return d;
    };
    out.turning.clear();
    out.leaning.clear();
    for (double t = 0; t <= out.duration; t += kMomentStep) {
        // Over three seconds, a look over the shoulder and back cancels out. A bend doesn't.
        const int i = std::min(count - 1, int(std::lround(t / kStep))), a = std::max(0, i - 15), b = std::min(count - 1, i + 15);
        out.turning.push_back(b > a ? float((heading[size_t(b)] - heading[size_t(a)]) / ((b - a) * kStep)) : 0.f);
        out.leaning.push_back(float(angleBetween(mean(i - 5, i + 6), mean(i - 300, i + 301)) / kDeg));
    }
}

std::vector<std::vector<Seen>> withoutFixtures(const std::vector<std::vector<Seen>>& looks, const std::vector<std::vector<Seen>>& even) {
    constexpr double kNear = 10, kLarge = 15, kOften = 0.35;
    const auto fixed = [&](const Seen& s) {
        if (s.size < kLarge || s.kind == Kind::Animal || even.size() < 8) return false;
        size_t there = 0;
        for (const auto& other : even)
            there += std::any_of(other.begin(), other.end(), [&](const Seen& o) {
                return o.size > 0.6 * s.size && o.size < 1.7 * s.size && angleBetween(o.body, s.body) / kDeg < kNear;
            });
        return double(there) >= kOften * double(even.size());
    };
    std::vector<std::vector<Seen>> out;
    for (const auto& look : looks) {
        out.emplace_back();
        for (const Seen& s : look)
            if (!fixed(s)) out.back().push_back(s);
    }
    return out;
}

std::vector<double> timesBetween(const std::vector<double>& times, const std::vector<Subject>& company, int parts) {
    constexpr double kFar = 12, kClose = 8;  // degrees moved, and across
    constexpr double kSure = 0.55;           // less is often a rock or a bush
    std::vector<bool> gap(times.size(), false);  // the one before each time
    for (const Subject& s : company) {
        if (s.kind == Kind::Vehicle) continue;  // passing cars are no highlight
        for (size_t i = 0; i < s.points.size(); ++i) {
            const auto& p = s.points[i];
            const auto k = size_t(std::lower_bound(times.begin(), times.end(), p.time - 1e-6) - times.begin());
            if (p.size < kClose || s.sure[i] < kSure || k >= times.size()) continue;
            if (k > 0 && (i == 0 || angleBetween(p.direction, s.points[i - 1].direction) / kDeg > kFar)) gap[k] = true;
            if (i + 1 == s.points.size() && k + 1 < times.size()) gap[k + 1] = true;
        }
    }
    std::vector<double> out;
    for (size_t k = 1; k < times.size(); ++k)
        for (int i = 1; gap[k] && i < parts; ++i) out.push_back(times[k - 1] + (times[k] - times[k - 1]) * i / parts);
    return out;
}

std::optional<Evidence> scout(const ScoutJob& job, std::unique_ptr<ThingFinder>& finder, const std::atomic<bool>& cancel,
                              const std::function<void(double)>& progress, std::string& error) try {
    if (!finder || (job.processor && finder->device() != "Processor")) {
        finder.reset();
        std::string unused;
        if (!job.processor) finder = ThingFinder::load(job.models, true, unused);
        if (!finder) finder = ThingFinder::load(job.models, false, error);
        if (!finder) return {};
    }
    // The small preview file is quicker to read and sharp enough for this.
    ReaderOptions options;
    options.sphere = job.sphere;
    options.keepOnCard = true;  // only the pictures looked at are fetched
    std::unique_ptr<ClipReader> reader;
    if (const auto small = findProxy(job.clip)) reader = ClipReader::open(*small, options, error);
    if (!reader) reader = ClipReader::open(job.clip, options, error);
    if (!reader) return {};
    error.clear();
    const ClipInfo clip = reader->info();
    Evidence out;
    out.duration = clip.duration;
    if (job.motion) readMotion(*job.motion, out);

    // A clip without sound still has pictures.
    if (clip.hasAudio || job.clip != clip.path) {
        std::string silent;
        if (auto heard = findSpeech(job.clip, job.speech, cancel, [&](double done) { progress(done * kSoundShare); }, silent, &out.loud)) out.heard = std::move(*heard);
    }

    const double every = finder->device() == "Processor" ? kEverySlow : kEvery;
    std::vector<double> times;
    std::vector<Sketch> sketches;
    std::vector<std::vector<Seen>> looks;
    double last = -1;
    for (double t = 0; t < clip.duration && !cancel; t += every) {
        // Jumping is much quicker than decoding what lies between, unless there is nowhere to land.
        std::optional<FrameSet> frames;
        if (reader->seek(t, false)) frames = reader->next();
        if (frames && frames->time < std::max(last + 0.01, t - every / 2) && reader->seek(t, true)) frames = reader->next();
        double unused = 0;
        reader->takeAudio(unused);  // or it would pile up
        if (!frames) break;
        if (frames->time <= last) continue;
        last = frames->time;
        const Rotation level = job.motion ? job.motion->bodyFromView(last, {false, true, false, 0}) : kNoRotation;
        // Facing one way, or every bend would look like new scenery.
        Sketch seen = sketch(clip, *frames, job.motion ? job.motion->bodyFromView(last, {false, true, true, 0}) : kNoRotation);
        if (seen.empty() || (!sketches.empty() && seen.size() != sketches.front().size())) continue;
        times.push_back(last);
        sketches.push_back(std::move(seen));
        looks.push_back(clip.projection == Projection::Flat ? lookFlat(*finder, clip, *frames) : Lookout::look(*finder, clip, *frames, level));
        progress(kSoundShare + kFirstShare * std::min(1.0, (t + every) / clip.duration));
    }
    if (cancel) return {};
    if (times.empty()) {
        error = "No pictures could be read from this clip.";
        return {};
    }
    out.scenery = changes(times, sketches, clip.duration);
    const auto join = [&](const std::vector<std::vector<Seen>>& seen, double least) {
        Lookout company(every);
        for (size_t i = 0; i < seen.size(); ++i) company.add(times[i], seen[i]);
        return company.subjects(least);
    };
    const auto even = looks;
    out.company = join(withoutFixtures(looks, even), 0.9 * every);
    if (clip.projection == Projection::Flat) return out;
    // Whoever overtakes is round the camera in seconds. The view can only follow them when it is known where they were.
    const auto more = timesBetween(times, join(withoutFixtures(looks, even), 0), int(std::lround(every / kFine)));
    for (size_t i = 0; i < more.size() && !cancel; ++i) {
        const auto place = std::lower_bound(times.begin(), times.end(), more[i]);
        if (reader->seek(more[i], true))
            if (const auto frames = reader->next(); frames && place != times.end() && frames->time < *place - 0.01 && (place == times.begin() || frames->time > *(place - 1) + 0.01)) {
                const Rotation level = job.motion ? job.motion->bodyFromView(frames->time, {false, true, false, 0}) : kNoRotation;
                looks.insert(looks.begin() + (place - times.begin()), Lookout::look(*finder, clip, *frames, level));
                times.insert(place, frames->time);
            }
        double unused = 0;
        reader->takeAudio(unused);
        progress(kSoundShare + kFirstShare + (1 - kSoundShare - kFirstShare) * double(i + 1) / double(more.size()));
    }
    if (cancel) return {};
    if (!more.empty()) out.company = join(withoutFixtures(looks, even), kLeastSeen);
    return out;
} catch (const std::exception& e) {
    finder.reset();  // it may be in any state
    error = std::string("Looking through the clip stopped because of a fault: ") + e.what();
    return {};
}

}  // namespace e360
