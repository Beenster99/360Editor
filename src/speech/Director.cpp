#include "speech/Director.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace e360 {
namespace {

constexpr double kAfter = 0.4;       // seconds the view stays after the last word
constexpr double kBreath = 0.5;      // a silence between words
constexpr double kLeastSpeech = 0.3; // seconds; shorter is a cough or a knock

constexpr double kLess = 0.35;

// Where the person is in the picture may drift this far before another keyframe is spent on it.
constexpr double kDrift = 2;  // degrees

SubjectPath pathOf(const Aim& aim, double from, double to) {
    SubjectPath out;
    const int steps = std::max(1, int(std::ceil((to - from) / 0.1)));
    size_t near = 0;
    for (int i = 0; i <= steps; ++i) {
        const double t = from + (to - from) * i / steps;
        auto d = aim.body;
        if (aim.path && !aim.path->points.empty()) {
            // On the way from one sighting to the next.
            const auto& p = aim.path->points;
            while (near + 2 < p.size() && p[near + 1].time <= t) ++near;
            const auto& a = p[near];
            const auto& b = p[std::min(near + 1, p.size() - 1)];
            const double f = b.time > a.time ? std::clamp((t - a.time) / (b.time - a.time), 0.0, 1.0) : 0;
            double n = 0;
            for (size_t c = 0; c < 3; ++c) d[c] = a.direction[c] + f * (b.direction[c] - a.direction[c]), n += d[c] * d[c];
            for (double& v : d) v /= std::sqrt(std::max(n, 1e-9));
        }
        out.points.push_back({t, d});
    }
    out.end = to;
    return out;
}

// Who to show while people speak: the choice that shows the wrong person for the shortest time, with every shot at least
// `shortest` long.
std::vector<Shot> shareOut(const std::vector<Speech>& speech, const Speech& span, double before, double shortest) {
    const auto number = [](int who) { return Shot::kSpeaker - who; };
    constexpr double kStep = 0.1, kSwitch = 0.3;  // seconds; a change has to be worth it
    const size_t steps = size_t(std::max(1.0, std::round((span.end - span.start) / kStep)));
    std::vector<int> speaking(steps, -1), last(steps, -1);  // who the view should be on at each step, and who was the last before
    bool both = false;
    int first = -1;
    for (const Speech& w : speech) {
        if (w.end <= span.start || w.start >= span.end) continue;
        const auto step = [&](double t) { return size_t(std::clamp(std::round((t - span.start) / kStep), 0.0, double(steps))); };
        for (size_t i = step(w.start - before); i < step(w.end); ++i) speaking[i] = w.who;
        if (first < 0) first = w.who;
        both = both || w.who != first;
    }
    first = std::max(first, 0);
    if (!both) return {{number(first), span.start}};
    for (size_t i = 0; i < steps; ++i) last[i] = speaking[i] >= 0 ? speaking[i] : i > 0 ? last[i - 1] : first;
    const size_t least = size_t(std::ceil(shortest / kStep - 1e-6));
    if (steps < 2 * least) {  // room for only one: the one who says most
        const auto second = std::count(speaking.begin(), speaking.end(), 1), other = std::count(speaking.begin(), speaking.end(), 0);
        return {{number(second > other), span.start}};
    }
    // best[who][i]: the least time wrong up to step i with a shot of `who` ending there, and where that shot began.
    std::array<std::vector<double>, 2> wrong, best;
    std::array<std::vector<size_t>, 2> began;
    for (int who = 0; who < 2; ++who) {
        auto& sum = wrong[size_t(who)];
        sum.assign(steps + 1, 0);
        for (size_t i = 0; i < steps; ++i) sum[i + 1] = sum[i] + (speaking[i] == 1 - who ? kStep : speaking[i] < 0 && last[i] != who ? kStep / 100 : 0);
        best[size_t(who)].assign(steps + 1, 1e9);
        began[size_t(who)].assign(steps + 1, 0);
    }
    std::array<double, 2> reach{1e9, 1e9};  // the best way to have got to a start that is long enough ago, less what was wrong by then
    std::array<size_t, 2> from{};
    for (size_t i = least; i <= steps; ++i) {
        const size_t at = i - least;
        for (size_t who = 0; who < 2; ++who) {
            const double before = at == 0 ? 0 : best[1 - who][at] + kSwitch;
            if (before - wrong[who][at] < reach[who]) reach[who] = before - wrong[who][at], from[who] = at;
        }
        for (size_t who = 0; who < 2; ++who) best[who][i] = reach[who] + wrong[who][i], began[who][i] = from[who];
    }
    std::vector<Shot> out;
    size_t who = best[1][steps] < best[0][steps], at = steps;
    while (at > 0) {
        at = began[who][at];
        out.push_back({number(int(who)), span.start + double(at) * kStep});
        who = 1 - who;
    }
    std::reverse(out.begin(), out.end());
    return out;
}

}  // namespace

std::vector<Speech> speechIn(const Heard& heard, double sensitivity) {
    const double least = 255 * (0.65 - 0.55 * std::clamp(sensitivity, 0.0, 1.0));
    std::vector<Speech> out;
    std::vector<double> spoken;
    // Next to clear speech, less will do: first words are often half lost in the noise.
    std::vector<bool> on(heard.size());
    for (size_t i = 0; i < heard.size(); ++i) on[i] = heard[i] >= least || (i > 0 && on[i - 1] && heard[i] >= least * kLess);
    for (size_t i = heard.size(); i-- > 1;) on[i - 1] = on[i - 1] || (on[i] && heard[i - 1] >= least * kLess);
    for (size_t i = 0; i < heard.size(); ++i) {
        if (!on[i]) continue;
        const double t = double(i) * kHeardStep;
        if (out.empty() || t - out.back().end > kBreath) {
            out.push_back({t, t, 0});
            spoken.push_back(0);
        }
        out.back().end = t + kHeardStep;
        if (heard[i] >= least) spoken.back() += kHeardStep;
    }
    size_t kept = 0;
    for (size_t i = 0; i < out.size(); ++i)
        if (spoken[i] > kLeastSpeech - 1e-6) out[kept++] = out[i];
    out.resize(kept);
    return out;
}

std::vector<Shot> planShots(const std::vector<Speech>& speech, double start, double end, int views, const TurnSettings& s) {
    views = std::max(1, views);
    const double shortest = std::max(s.shortest, s.turn + 0.5);
    // When the view is on the speaker.
    std::vector<Speech> on;
    const auto join = [&](Speech next, double gap) {
        if (!on.empty() && next.start - on.back().end < gap) on.back() = {std::min(on.back().start, next.start), std::max(on.back().end, next.end), 0};
        else on.push_back(next);
    };
    for (const Speech& w : speech)
        if (w.end > start && w.start < end) join(w, s.pause);
    auto spoken = std::exchange(on, {});
    for (Speech w : spoken) {
        w = {std::max(start, w.start - s.before), std::min(end, w.end + kAfter), 0};
        w.end = std::min(end, std::max(w.end, w.start + shortest));
        w.start = std::max(start, std::min(w.start, w.end - shortest));  // speech at the very end
        join(w, shortest);
    }
    if (!on.empty() && on.front().start - start < shortest) on.front().start = start;
    if (!on.empty() && end - on.back().end < shortest) on.back().end = end;

    std::vector<Shot> out;
    int turn = 0;
    const auto look = [&](double from, double to) {
        if (to - from < 1e-6) return;
        const int parts = views > 1 ? std::max(1, int(std::min(std::ceil((to - from) / std::max(s.longest, shortest)), std::floor((to - from) / shortest)))) : 1;
        for (int i = 0; i < parts; ++i) out.push_back({turn++ % views, from + (to - from) * i / parts});
    };
    double at = start;
    for (const Speech& w : on) {
        look(at, w.start);
        for (const Shot& shot : shareOut(speech, w, s.before, shortest)) out.push_back(shot);
        at = w.end;
    }
    look(at, end);
    if (out.empty()) out.push_back({0, start});
    return out;
}

CameraTrack directShots(const std::vector<Shot>& shots, double last, double frame, const std::vector<Aim>& speakers, const std::vector<Aim>& views,
                        const TurnSettings& s, const Stabilizer* stabilizer, const StabilizeSettings& steady) {
    CameraTrack out;
    const bool cut = s.turn <= 0;
    for (size_t i = 0; i < shots.size(); ++i) {
        const Shot& shot = shots[i];
        const Aim& aim = shot.onSpeaker() ? speakers[std::min(shot.who(), speakers.size() - 1)] : views[size_t(shot.view) % views.size()];
        const bool final = i + 1 == shots.size();
        // From when the view has arrived until it leaves.
        const double from = std::min(last, i == 0 || cut ? shot.start : shot.start + s.turn);
        const double to = std::max(from, final ? last : cut ? shots[i + 1].start - frame : shots[i + 1].start);
        CameraTrack part;
        if (aim.onCamera && to > from) {
            const SubjectPath path = pathOf(aim, from, to);
            Follow follow;
            follow.calm = 0.7;
            CameraTrack look;
            look.still = aim.pose;
            const FollowCamera camera(look, follow, makeTrail(path, stabilizer, steady), to);
            part = keyframesFor(camera, look, from, to, to, frame, kDrift);
        } else {
            part.insert({from, aim.pose});
            if (to > from && !cut && !final) part.insert({to, aim.pose});
        }
        if (cut && !part.keys.empty()) part.keys.back().ease = Ease::Hold;
        for (const Keyframe& k : part.keys) out.insert(k);
    }
    if (!out.keys.empty()) out.still = out.keys.front().pose;
    return out;
}

}  // namespace e360
