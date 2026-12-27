#include "track/SubjectTracker.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace e360 {
namespace {

constexpr double kDeg = std::numbers::pi / 180;
constexpr double kMinFov = 12, kMaxFov = 110;
constexpr double kRoom = 3;  // the window is this many times the size of the subject

Direction unit(Direction d) {
    const double n = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    if (n < 1e-9) return {0, 1, 0};
    for (double& v : d) v /= n;
    return d;
}
Direction cross(const Direction& a, const Direction& b) {
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
double dot(const Direction& a, const Direction& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

double overlap(double aLeft, double aRight, double aTop, double aBottom, double bLeft, double bRight, double bTop, double bBottom) {
    const double w = std::min(aRight, bRight) - std::max(aLeft, bLeft), h = std::min(aBottom, bBottom) - std::max(aTop, bTop);
    if (w <= 0 || h <= 0) return 0;
    return w * h / ((aRight - aLeft) * (aBottom - aTop) + (bRight - bLeft) * (bBottom - bTop) - w * h);
}

double fovFor(double size) { return std::clamp(size * kRoom, kMinFov, kMaxFov); }

}  // namespace

SubjectTracker::SubjectTracker(SubjectModel& model, std::shared_ptr<const ClipInfo> clip,
                               std::shared_ptr<const Stabilizer> motion)
    : m_model(model), m_clip(std::move(clip)), m_motion(std::move(motion)) {}

Rotation SubjectTracker::bodyFromWorld(double time) const {
    StabilizeSettings still;
    still.steady = false;
    still.level = still.lockDirection = true;
    return m_motion ? m_motion->bodyFromView(time, still) : kNoRotation;
}

void SubjectTracker::aim(const Direction& world, const Rotation& toBody) {
    // Upright wherever that means something. Overhead it doesn't, so there the window keeps the way up it had,
    // rather than spinning round as the subject passes.
    const double level = 1 - world[2] * world[2];
    Direction up = m_up;
    up[2] += 0.5 * level;
    const double along = dot(up, world);
    for (size_t i = 0; i < 3; ++i) up[i] -= along * world[i];
    m_up = unit(up);
    const Direction right = cross(world, m_up);
    Rotation r;
    for (size_t i = 0; i < 3; ++i) {
        r[i * 3] = right[i];
        r[i * 3 + 1] = world[i];
        r[i * 3 + 2] = m_up[i];
    }
    m_window.bodyFromWindow = compose(toBody, r);
}

bool SubjectTracker::draw(const FrameSet& frames) {
    return drawWindow(*m_clip, frames, m_window, SubjectModel::kPicture, m_rgb);
}

// The largest connected patch of the outline. Stray specks elsewhere are not the subject.
SubjectTracker::Blob SubjectTracker::measure(const std::vector<float>& mask) {
    constexpr int n = SubjectModel::kMask;
    std::vector<uint8_t> done(mask.size());
    std::vector<int> stack;
    Blob best;
    for (int start = 0; start < n * n; ++start) {
        if (done[size_t(start)] || mask[size_t(start)] <= 0) continue;
        int count = 0, left = n, right = -1, top = n, bottom = -1;
        double x = 0, y = 0;
        stack.assign(1, start);
        done[size_t(start)] = 1;
        while (!stack.empty()) {
            const int i = stack.back(), px = i % n, py = i / n;
            stack.pop_back();
            ++count;
            x += px;
            y += py;
            left = std::min(left, px); right = std::max(right, px);
            top = std::min(top, py); bottom = std::max(bottom, py);
            const auto visit = [&](int to) {
                if (done[size_t(to)] || mask[size_t(to)] <= 0) return;
                done[size_t(to)] = 1;
                stack.push_back(to);
            };
            if (px > 0) visit(i - 1);
            if (px < n - 1) visit(i + 1);
            if (py > 0) visit(i - n);
            if (py < n - 1) visit(i + n);
        }
        const double area = double(count) / (n * n);
        if (area > best.area)
            best = {(x / count + 0.5) / n, (y / count + 0.5) / n, double(left) / n, double(right + 1) / n,
                    double(top) / n, double(bottom + 1) / n, area};
    }
    return best;
}

void SubjectTracker::settle(const Blob& blob, const Rotation& toBody, Sighting& out) {
    out.seen = true;
    out.body = m_window.at(blob.x, blob.y);
    m_world = unrotate(toBody, out.body);
    const double across = angleBetween(m_window.at(blob.left, blob.y), m_window.at(blob.right, blob.y));
    const double tall = angleBetween(m_window.at(blob.x, blob.top), m_window.at(blob.x, blob.bottom));
    out.size = std::max(across, tall) / kDeg;
}

bool SubjectTracker::pickBox(const FrameSet& frames, const std::vector<Direction>& corners, const Rotation& toBody,
                             float wanted, const Direction* inside, Sighting& out) {
    Direction middle{0, 0, 0};
    for (const auto& p : corners)
        for (size_t i = 0; i < 3; ++i) middle[i] += p[i];
    middle = unit(middle);
    double reach = 0;
    for (const auto& p : corners) reach = std::max(reach, angleBetween(middle, p));
    m_window.fov = fovFor(1.5 * reach / kDeg);  // from the middle to a corner, as the length of a side
    aim(unrotate(toBody, middle), toBody);
    if (!draw(frames)) return false;
    double left = 1, right = 0, top = 1, bottom = 0;
    for (const auto& p : corners)
        if (const auto at = m_window.pointOf(p)) {
            left = std::min(left, (*at)[0]); right = std::max(right, (*at)[0]);
            top = std::min(top, (*at)[1]); bottom = std::max(bottom, (*at)[1]);
        }
    SubjectModel::Prompt where;
    where.box = true;
    where.points = {float(left), float(top), float(right), float(bottom)};
    for (float& v : where.points) v = std::clamp(v, 0.0f, 1.0f) * float(SubjectModel::kPicture);
    const SubjectModel::Look look = m_model.pick(m_rgb.data(), where);
    const int choice = int(std::max_element(look.quality.begin(), look.quality.end()) - look.quality.begin());
    const auto& mask = look.mask[size_t(choice)];
    const Blob blob = measure(mask);
    if (blob.area <= 0 || look.quality[size_t(choice)] < wanted) return false;
    if (inside) {
        const auto at = m_window.pointOf(*inside);
        const auto cell = [](double v) { return std::clamp(int(v * SubjectModel::kMask), 0, SubjectModel::kMask - 1); };
        if (!at || mask[size_t(cell((*at)[1]) * SubjectModel::kMask + cell((*at)[0]))] <= 0) return false;
    }
    settle(blob, toBody, out);
    m_size = out.size;
    m_outline = mask;
    m_model.remember(choice);
    return true;
}

Sighting SubjectTracker::start(const FrameSet& frames, const std::vector<Direction>& prompt) {
    Sighting out;
    out.time = m_time = m_lastSeen = frames.time;
    if (prompt.empty()) return out;
    const Rotation toBody = bodyFromWorld(frames.time);
    m_up = {0, 0, 1};
    m_speed = {0, 0, 0};
    if (prompt.size() > 1) {
        pickBox(frames, prompt, toBody, 0.2f, nullptr, out);
        return out;
    }

    // A click means the whole of what was clicked: a person, not their shirt. The model offers a part, a larger
    // part and a whole, and is often sure only of the parts. So ask about each again, largest first, with a box
    // round it: it is then sure of a whole that is really one thing.
    m_window.fov = 60;
    aim(unrotate(toBody, prompt[0]), toBody);
    if (!draw(frames)) return out;
    SubjectModel::Prompt where;
    where.points = {SubjectModel::kPicture / 2.f, SubjectModel::kPicture / 2.f, 0, 0};
    const SubjectModel::Look look = m_model.pick(m_rgb.data(), where);
    struct Offer { std::vector<Direction> corners; double area; float quality; };
    std::vector<Offer> offers;
    for (size_t i = 0; i < SubjectModel::kChoices; ++i) {
        const Blob b = measure(look.mask[i]);
        // Most of the scene is not a subject.
        if (b.area <= 0 || b.area > 0.35 || b.size() > 0.8 || look.quality[i] < 0.08f) continue;
        offers.push_back({{m_window.at(b.left, b.top), m_window.at(b.right, b.top), m_window.at(b.right, b.bottom),
                           m_window.at(b.left, b.bottom)}, b.area, look.quality[i]});
    }
    std::sort(offers.begin(), offers.end(), [](const Offer& a, const Offer& b) { return a.area > b.area; });
    for (const Offer& o : offers)
        if (pickBox(frames, o.corners, toBody, 0.75f, &prompt[0], out)) return out;
    // Nothing certain. Take the likeliest, unless even that is a poor guess.
    const auto best = std::max_element(offers.begin(), offers.end(), [](const Offer& a, const Offer& b) { return a.quality < b.quality; });
    if (best != offers.end() && best->quality > 0.4f) pickBox(frames, best->corners, toBody, 0.4f, &prompt[0], out);
    return out;
}

Sighting SubjectTracker::next(const FrameSet& frames) {
    Sighting out;
    out.time = frames.time;
    const double step = std::max(1e-3, frames.time - m_time);
    m_time = frames.time;
    const Rotation toBody = bodyFromWorld(frames.time);

    // Point the window at where the subject should be by now. A hidden one is not expected to go far.
    const double hidden = m_time - step - m_lastSeen > 1e-6 ? m_time - step - m_lastSeen : 0;
    if (hidden > 0)
        for (double& v : m_speed) v *= std::exp(-step / 0.5);
    const Direction before = m_world;
    for (size_t i = 0; i < 3; ++i) m_world[i] += m_speed[i] * step;
    m_world = unit(m_world);
    aim(m_world, toBody);
    // Changes size gently, so that what the model remembers still looks alike. Opens up to search.
    double fov = fovFor(m_size);
    if (hidden > 0) fov = std::min(kMaxFov, std::max(fov, m_window.fov) * std::exp(0.5 * step));
    const double most = std::exp(1.2 * step);
    m_window.fov = std::clamp(fov, m_window.fov / most, m_window.fov * most);

    out.body = m_window.at(0.5, 0.5);
    out.size = m_size;
    if (!draw(frames)) return out;
    const SubjectModel::Look look = m_model.find(m_rgb.data());

    // Of the three outlines, prefer a good one that is about where, and as big as, the subject should be.
    const double half = 0.5 * std::tan(m_size * kDeg / 2) / std::tan(m_window.fov * kDeg / 2);
    int choice = -1;
    double best = 0;
    Blob chosen;
    if (look.present > 0)
        for (int i = 0; i < SubjectModel::kChoices; ++i) {
            const Blob b = measure(look.mask[size_t(i)]);
            if (b.area <= 0 || look.quality[size_t(i)] < 0.3f) continue;
            const double r = std::max(half, b.size() / 4), cx = (b.left + b.right) / 2, cy = (b.top + b.bottom) / 2, s = b.size() / 2;
            const double fit = overlap(cx - s, cx + s, cy - s, cy + s, 0.5 - r, 0.5 + r, 0.5 - r, 0.5 + r);
            const double score = look.quality[size_t(i)] + 0.3 * fit;
            if (score <= best) continue;
            best = score;
            choice = i;
            chosen = b;
        }
    if (choice < 0) {
        m_outline.clear();
        return out;
    }
    settle(chosen, toBody, out);
    m_outline = look.mask[size_t(choice)];
    // A doubtful look still says where the subject is, but is not worth learning from.
    if (look.quality[size_t(choice)] > 0.5f && look.present > 1) m_model.remember(choice);

    const double since = m_time - m_lastSeen;
    const double keep = std::exp(-step / 0.15);
    for (size_t i = 0; i < 3; ++i) {
        // After a gap the subject may turn up anywhere: that is a jump, not a speed.
        const double now = hidden > 0 ? 0 : (m_world[i] - before[i]) / since;
        m_speed[i] = m_speed[i] * keep + now * (1 - keep);
    }
    m_size += (out.size - m_size) * (1 - std::exp(-step / 0.3));
    m_lastSeen = m_time;
    return out;
}

}  // namespace e360
