#include "render/Shadow.h"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace e360 {
namespace {

using Vector = std::array<double, 3>;
constexpr int N = ShadowFinder::kSize;
constexpr size_t kCells = size_t(N) * N;

double dot(const Vector& a, const Vector& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
Vector scaled(const Vector& v, double by) { return {v[0] * by, v[1] * by, v[2] * by}; }
Vector minus(const Vector& a, const Vector& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
Vector cross(const Vector& a, const Vector& b) {
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
double length(const Vector& v) { return std::sqrt(dot(v, v)); }
Vector column(const Rotation& r, size_t c) { return {r[c], r[3 + c], r[6 + c]}; }

// Axes that look along `forward`, with x as near to `right` as can be.
std::optional<Rotation> looking(Vector forward, Vector right) {
    const double far = length(forward);
    if (far < 1e-6) return {};
    forward = scaled(forward, 1 / far);
    right = minus(right, scaled(forward, dot(right, forward)));
    const double wide = length(right);
    if (wide < 1e-6) return {};
    right = scaled(right, 1 / wide);
    const Vector up = cross(right, forward);
    return Rotation{right[0], forward[0], up[0], right[1], forward[1], up[1], right[2], forward[2], up[2]};
}

// The mean over a square of 2 * r + 1 cells, of what there is of it inside the picture.
std::vector<float> mean(const std::vector<float>& in, int r) {
    std::vector<float> across(kCells), out(kCells);
    float part[N];  // one over how many cells there are
    for (int i = 0; i < N; ++i) part[i] = 1.0f / float(std::min(i + r, N - 1) - std::max(i - r, 0) + 1);
    // Whole rows at a time, which the compiler can do several cells at once.
    float sum[N] = {};
    const auto add = [&](int y, float sign) {
        const float* row = &in[size_t(y) * N];
        for (int x = 0; x < N; ++x) sum[x] += sign * row[x];
    };
    for (int y = 0; y < r; ++y) add(y, 1);
    for (int y = 0; y < N; ++y) {
        if (y + r < N) add(y + r, 1);
        if (y - r > 0) add(y - r - 1, -1);
        float* to = &across[size_t(y) * N];
        for (int x = 0; x < N; ++x) to[x] = sum[x] * part[y];
    }
    for (int y = 0; y < N; ++y) {
        const float* from = &across[size_t(y) * N];
        float* to = &out[size_t(y) * N];
        float run = 0;
        for (int x = 0; x < r; ++x) run += from[x];
        for (int x = 0; x < N; ++x) {
            if (x + r < N) run += from[x + r];
            if (x - r > 0) run -= from[x - r - 1];
            to[x] = run * part[x];
        }
    }
    return out;
}

template <class T> double middle(std::vector<T>& v) {
    if (v.empty()) return 0;
    const auto at = v.begin() + std::ptrdiff_t(v.size() / 2);
    std::nth_element(v.begin(), at, v.end());
    return double(*at);
}

double smoothstep(double low, double high, double v) {
    const double t = std::clamp((v - low) / (high - low), 0.0, 1.0);
    return t * t * (3 - 2 * t);
}

// How far a cell is from the middle, where the box's edge is 1.
double outward(int x, int y) {
    const auto off = [](int i) { return std::abs((i + 0.5) / N * 2 - 1) * ShadowFinder::kReach; };
    return std::max(off(x), off(y));
}

// The value that best parts the dark from the light, after Otsu.
float parting(const std::vector<float>& v) {
    const auto [low, high] = std::minmax_element(v.begin(), v.end());
    const double from = *low, span = std::max(1e-6, double(*high) - from);
    constexpr int kBins = 128;
    std::array<double, kBins> count{};
    for (const float x : v) ++count[size_t(std::clamp(int((x - from) / span * kBins), 0, kBins - 1))];
    double all = 0, total = double(v.size());
    for (int i = 0; i < kBins; ++i) all += i * count[size_t(i)];
    double below = 0, sum = 0, best = -1;
    int at = 0;
    for (int i = 0; i + 1 < kBins; ++i) {
        below += count[size_t(i)];
        sum += i * count[size_t(i)];
        if (below <= 0 || below >= total) continue;
        const double apart = sum / below - (all - sum) / (total - below), spread = below * (total - below) * apart * apart;
        if (spread > best) best = spread, at = i;
    }
    return float(from + span * (at + 1) / kBins);
}

struct Patch {
    std::vector<int> cells;
    int inBox = 0;
    bool touchesEdge = false;
};

// The connected pieces of what is marked.
std::vector<Patch> patches(const std::vector<uint8_t>& marked) {
    std::vector<uint8_t> left = marked;
    std::vector<Patch> out;
    for (int start = 0; start < int(kCells); ++start) {
        if (!left[size_t(start)]) continue;
        Patch p;
        p.cells.push_back(start);
        left[size_t(start)] = 0;
        for (size_t i = 0; i < p.cells.size(); ++i) {
            const int c = p.cells[i], x = c % N, y = c / N;
            p.inBox += outward(x, y) < 1;
            p.touchesEdge = p.touchesEdge || x == 0 || y == 0 || x == N - 1 || y == N - 1;
            for (const auto& [nx, ny] : {std::pair{x - 1, y}, {x + 1, y}, {x, y - 1}, {x, y + 1}}) {
                if (nx < 0 || ny < 0 || nx >= N || ny >= N) continue;
                const int n = ny * N + nx;
                if (left[size_t(n)]) left[size_t(n)] = 0, p.cells.push_back(n);
            }
        }
        out.push_back(std::move(p));
    }
    return out;
}

}  // namespace

Rotation opposite(const Rotation& r) { return {r[0], r[3], r[6], r[1], r[4], r[7], r[2], r[5], r[8]}; }

ShadowBox turned(const ShadowBox& box, const Rotation& by) {
    ShadowBox out = box;
    for (size_t r = 0; r < 3; ++r)
        for (size_t c = 0; c < 3; ++c) {
            out.axes[r * 3 + c] = 0;
            for (size_t k = 0; k < 3; ++k) out.axes[r * 3 + c] += by[r * 3 + k] * box.axes[k * 3 + c];
        }
    return out;
}

Rotation bodyFromWorld(const Stabilizer* stabilizer, double time) {
    StabilizeSettings still;
    still.lockDirection = true;
    return stabilizer ? stabilizer->bodyFromView(time, still) : kNoRotation;
}

std::optional<ShadowBox> boxRound(const std::vector<Vector>& directions, const Vector& right) {
    Vector sum{};
    for (const Vector& d : directions)
        for (size_t i = 0; i < 3; ++i) sum[i] += d[i];
    auto axes = looking(sum, right);
    if (!axes) return {};
    ShadowBox box;
    // Twice, because the middle of the box is not quite the mean of the directions.
    for (int round = 0; round < 2; ++round) {
        double low[2] = {1e9, 1e9}, high[2] = {-1e9, -1e9};
        const Vector x = column(*axes, 0), y = column(*axes, 1), z = column(*axes, 2);
        for (const Vector& d : directions) {
            const double away = 1 + dot(d, y) / length(d);
            if (away < 0.5) return {};  // more than 120 degrees off
            const double at[2] = {2 * dot(d, x) / length(d) / away, 2 * dot(d, z) / length(d) / away};
            for (int i = 0; i < 2; ++i) low[i] = std::min(low[i], at[i]), high[i] = std::max(high[i], at[i]);
        }
        box = {*axes, (high[0] - low[0]) / 2, (high[1] - low[1]) / 2};
        if (round) break;
        const double px = (low[0] + high[0]) / 2, pz = (low[1] + high[1]) / 2, k = (px * px + pz * pz) / 4;
        Vector to{};
        for (size_t i = 0; i < 3; ++i) to[i] = (px * x[i] + (1 - k) * y[i] + pz * z[i]) / (1 + k);
        axes = looking(to, x);
        if (!axes) return {};
    }
    if (box.halfWidth < 0.01 || box.halfHeight < 0.01) return {};
    return box;
}

ShadowSettings shadowAt(const std::vector<ShadowMark>& marks, double strength, const Stabilizer* stabilizer, double time) {
    if (marks.empty() || strength <= 0) return {};
    const auto after = std::upper_bound(marks.begin(), marks.end(), time, [](double t, const ShadowMark& m) { return t < m.time; });
    ShadowBox box = after == marks.begin() ? marks.front().box : std::prev(after)->box;
    if (after != marks.begin() && after != marks.end()) {
        const ShadowMark &a = *std::prev(after), &b = *after;
        const double part = (time - a.time) / std::max(1e-6, b.time - a.time);
        const auto mix = [&](double p, double q) { return p + (q - p) * part; };
        Vector forward, right;
        for (size_t i = 0; i < 3; ++i) {
            forward[i] = mix(a.box.axes[i * 3 + 1], b.box.axes[i * 3 + 1]);
            right[i] = mix(a.box.axes[i * 3], b.box.axes[i * 3]);
        }
        if (const auto axes = looking(forward, right))
            box = {*axes, mix(a.box.halfWidth, b.box.halfWidth), mix(a.box.halfHeight, b.box.halfHeight)};
    }
    return {turned(box, bodyFromWorld(stabilizer, time)), std::min(strength, 1.0)};
}

const ShadowFinder::Shadow& ShadowFinder::update(const uint8_t* picture, bool rowsDown, double time) {
    const double passed = std::abs(time - m_time);
    const bool fresh = !m_any || passed > 0.5;
    if (!fresh && passed < 1e-6) return m_shadow;
    // How much of an earlier answer to keep, for something that settles in `seconds`.
    const auto keep = [&](double seconds) { return fresh ? 0.0 : std::exp(-passed / seconds); };
    m_time = time;
    m_any = true;

    std::vector<float> colour[3], light(kCells);
    for (auto& c : colour) c.resize(kCells);
    static const auto logs = [] {
        std::array<float, 256> t{};
        for (size_t i = 0; i < 256; ++i) t[i] = std::log(float(i) / 255 + 0.02f);
        return t;
    }();
    for (int y = 0; y < N; ++y) {
        const uint8_t* row = picture + ptrdiff_t(rowsDown ? N - 1 - y : y) * N * 4;
        for (int x = 0; x < N; ++x) {
            const size_t i = size_t(y) * N + size_t(x);
            for (size_t c = 0; c < 3; ++c) colour[c][i] = logs[row[x * 4 + int(c)]];
            light[i] = 0.3f * colour[0][i] + 0.55f * colour[1][i] + 0.15f * colour[2][i];
        }
    }
    if (fresh) m_mean = light;
    else {
        const float old = float(keep(0.12));
        for (size_t i = 0; i < kCells; ++i) m_mean[i] += (light[i] - m_mean[i]) * (1 - old);
    }

    // Dark patches that lie mostly in the box, with the bright spots in them.
    const std::vector<float> calm = mean(mean(m_mean, 1), 1);
    const float limit = parting(calm);
    std::vector<uint8_t> dark(kCells);
    for (size_t i = 0; i < kCells; ++i) dark[i] = calm[i] < limit;
    constexpr double kBoxCells = double(kCells) / (kReach * kReach);
    std::vector<Patch> found = patches(dark);
    int largest = 0;
    double darkest = 0;  // the middle brightness of the largest one
    for (const Patch& p : found) {
        if (p.inBox <= largest) continue;
        largest = p.inBox;
        std::vector<float> all;
        for (const int c : p.cells) all.push_back(calm[size_t(c)]);
        darkest = middle(all);
    }
    std::vector<uint8_t> shadow(kCells, 0);
    int covered = 0;
    for (const Patch& p : found) {
        if (p.inBox < 0.003 * kBoxCells || p.inBox < 0.4 * double(p.cells.size())) continue;
        // A head or a stick can come loose from the rest, but is as dark. Stains and stones mostly are not.
        if (p.inBox < 0.5 * largest) {
            double sum = 0;
            for (const int c : p.cells) sum += double(calm[size_t(c)]);
            if (sum / double(p.cells.size()) > (double(limit) + darkest) / 2) continue;
        }
        for (const int c : p.cells) shadow[size_t(c)] = 1;
        covered += p.inBox;
    }
    for (size_t i = 0; i < kCells; ++i) dark[i] = !shadow[i];
    for (const Patch& p : patches(dark))
        if (!p.touchesEdge && double(p.cells.size()) < 0.08 * kBoxCells)
            for (const int c : p.cells) shadow[size_t(c)] = 1;

    // The edge as this picture has it: the cover is made a straight line of the brightness in every small square, which follows
    // what can be seen there (a guided filter).
    std::vector<float> cover(shadow.begin(), shadow.end());
    {
        constexpr int r = 4;
        const std::vector<float> guide = mean(light, 1);
        std::vector<float> both(kCells), square(kCells);
        for (size_t i = 0; i < kCells; ++i) both[i] = guide[i] * cover[i], square[i] = guide[i] * guide[i];
        const auto mg = mean(guide, r), mc = mean(cover, r), mb = mean(both, r), ms = mean(square, r);
        std::vector<float> a(kCells), b(kCells);
        for (size_t i = 0; i < kCells; ++i) {
            a[i] = std::min(0.0f, (mb[i] - mg[i] * mc[i]) / (ms[i] - mg[i] * mg[i] + 0.01f));
            b[i] = mc[i] - a[i] * mg[i];
        }
        const auto ma = mean(a, r), mbb = mean(b, r);
        for (size_t i = 0; i < kCells; ++i) cover[i] = std::clamp((ma[i] * guide[i] + mbb[i] - 0.1f) / 0.8f, 0.0f, 1.0f);
    }

    // What the shadow takes away: the ground just inside it against the same ground just outside.
    std::vector<float> in(kCells), out(kCells);
    for (size_t i = 0; i < kCells; ++i) in[i] = cover[i] > 0.97f, out[i] = cover[i] < 0.03f;
    constexpr int kNear = 12;
    const auto inside = mean(in, kNear), outside = mean(out, kNear);
    std::array<double, 3> drop{};
    for (size_t c = 0; c < 3; ++c) {
        std::vector<float> a(kCells), b(kCells), steps;
        for (size_t i = 0; i < kCells; ++i) a[i] = colour[c][i] * in[i], b[i] = colour[c][i] * out[i];
        const auto ma = mean(a, kNear), mb = mean(b, kNear);
        for (int y = 0; y < N; ++y)
            for (int x = 0; x < N; ++x) {
                const size_t i = size_t(y) * N + size_t(x);
                if (inside[i] > 0.15f && outside[i] > 0.15f && outward(x, y) < 1.1) steps.push_back(mb[i] / outside[i] - ma[i] / inside[i]);
            }
        drop[c] = std::clamp(middle(steps), 0.0, 2.2);
    }
    // Under a cloud there is nothing to take away.
    double sure = covered < 0.02 * kBoxCells ? 0 : smoothstep(0.15, 0.35, 0.3 * drop[0] + 0.55 * drop[1] + 0.15 * drop[2]);
    // A shadow may run on to someone's feet, out of one side of the box. What crosses more of its edge is something else that is
    // dark, such as the whole road or a bush, and is better left as it is.
    int edge = 0, crossed = 0;
    for (int y = 0; y < N; ++y)
        for (int x = 0; x < N; ++x)
            if (const double at = outward(x, y); at >= 1 && at < 1.02) ++edge, crossed += shadow[size_t(y) * N + size_t(x)];
    sure *= 1 - smoothstep(0.2, 0.35, double(crossed) / edge);
    m_sure += (sure - m_sure) * (1 - keep(0.3));
    if (sure > 0)
        for (size_t c = 0; c < 3; ++c) m_drop[c] += (drop[c] - m_drop[c]) * (1 - keep(0.4));

    // What is seen in a picture without a clear shadow is no reason to give up the shape it had.
    const bool first = fresh || m_shadow.cover.size() != kCells;
    m_shadow.cover.resize(kCells);
    for (int y = 0; y < N; ++y)
        for (int x = 0; x < N; ++x) {
            const size_t i = size_t(y) * N + size_t(x);
            const double now = 255 * double(cover[i]) * (1 - smoothstep(1.0, 1.35, outward(x, y))), was = first ? now : m_shadow.cover[i];
            m_shadow.cover[i] = uint8_t(std::lround(was + (now - was) * sure));
        }
    for (size_t c = 0; c < 3; ++c) m_shadow.light[c] = float(std::exp(-m_drop[c] * m_sure));
    return m_shadow;
}

}  // namespace e360
