#include "app/ShadowMarker.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace e360 {
namespace {

constexpr double kDeg = std::numbers::pi / 180;
const QString kMarks = QStringLiteral("shadow.marks"), kStrength = QStringLiteral("shadow.strength");

QVariantMap written(const ShadowMark& m) {
    const Rotation& a = m.box.axes;
    const double yaw = std::atan2(a[1], a[4]), pitch = std::asin(std::clamp(a[7], -1.0, 1.0));
    // How far the box's x is turned from level, about its middle.
    const Rotation level = poseMatrix({yaw / kDeg, pitch / kDeg, 0});
    double across = 0, up = 0;
    for (size_t i = 0; i < 9; i += 3) across += a[i] * level[i], up += a[i] * level[i + 2];
    return {{"time", m.time}, {"yaw", yaw / kDeg}, {"pitch", pitch / kDeg}, {"roll", std::atan2(-up, across) / kDeg},
            {"width", 4 * std::atan(m.box.halfWidth / 2) / kDeg}, {"height", 4 * std::atan(m.box.halfHeight / 2) / kDeg}};
}

QVariantList written(const std::vector<ShadowMark>& marks) {
    QVariantList out;
    for (const ShadowMark& m : marks) out << written(m);
    return out;
}

}  // namespace

std::vector<ShadowMark> shadowMarksOf(const QVariantMap& settings) {
    std::vector<ShadowMark> out;
    for (const QVariant& v : settings.value(kMarks).toList()) {
        const QVariantMap m = v.toMap();
        const auto half = [&](const char* name) { return 2 * std::tan(std::clamp(m.value(name).toDouble(), 0.0, 240.0) / 4 * kDeg); };
        const ShadowMark mark{m.value("time").toDouble(),
                              {poseMatrix({m.value("yaw").toDouble(), m.value("pitch").toDouble(), m.value("roll").toDouble()}), half("width"), half("height")}};
        if (std::isfinite(mark.time) && mark.box.halfWidth > 0.005 && mark.box.halfHeight > 0.005) out.push_back(mark);
    }
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.time < b.time; });
    return out;
}

double shadowStrengthOf(const QVariantMap& settings) {
    const double v = settings.value(kStrength, 1.0).toDouble();
    return v > 0 ? std::min(v, 1.0) : 0;
}

ShadowMarker::ShadowMarker(Player* player, Project* project, QObject* parent) : QObject(parent), m_player(player), m_project(project) {
    connect(player, &Player::presented, this, &ShadowMarker::show);
    connect(player, &Player::viewChanged, this, &ShadowMarker::show);
    connect(player, &Player::stabilizeChanged, this, [this] { show(); emit changed(); });
    connect(project, &Project::changed, this, [this] { show(); emit changed(); });
    connect(player, &Player::clipChanged, this, [this] { setPicking(false); m_message.clear(); emit changed(); });
    connect(player, &Player::playingChanged, this, [this] { if (m_player->playing()) setPicking(false); });
}

// Without its motion data a shadow would be put down in the wrong place.
bool ShadowMarker::ready() const { return m_player->is360() && m_player->loaded() && m_player->motion() != "reading"; }

int ShadowMarker::marks() const { return int(m_project->here().settings.value(kMarks).toList().size()); }

void ShadowMarker::setPicking(bool on) {
    on = on && ready();
    if (on == m_picking) return;
    m_picking = on;
    if (on) m_player->pause();
    m_message.clear();
    emit changed();
}

void ShadowMarker::pick(double x0, double y0, double x1, double y1) {
    const SphereView* view = m_player->view();
    if (!m_picking || !view || !view->shown()) return;
    std::vector<std::array<double, 3>> outline;
    for (const double at : {0.0, 0.25, 0.5, 0.75, 1.0})
        for (const auto& [x, y] : {std::pair{x0 + (x1 - x0) * at, y0}, {x0 + (x1 - x0) * at, y1}, {x0, y0 + (y1 - y0) * at}, {x1, y0 + (y1 - y0) * at}})
            if (const auto d = view->directionAt(x, y)) outline.push_back(*d);
    std::optional<ShadowBox> box;
    if (std::abs(x1 - x0) >= 8 && std::abs(y1 - y0) >= 8 && !outline.empty()) {
        std::array<double, 3> right{};
        const Rotation pose = poseMatrix(view->framedPose()), &body = view->bodyFromView();
        for (size_t r = 0; r < 3; ++r)
            for (size_t k = 0; k < 3; ++k) right[r] += body[r * 3 + k] * pose[k * 3];
        box = boxRound(outline, right);
    }
    if (!box) {
        m_message = tr("Drag a box round the whole shadow.");
        emit changed();
        return;
    }
    const double time = view->shown()->frames.time;
    std::vector<ShadowMark> marks = shadowMarksOf(m_project->here().settings);
    std::erase_if(marks, [&](const ShadowMark& m) { return std::abs(m.time - time) < 0.5; });
    marks.push_back({time, turned(*box, opposite(bodyFromWorld(m_player->stabilizer().get(), time)))});
    std::sort(marks.begin(), marks.end(), [](const auto& a, const auto& b) { return a.time < b.time; });
    setPicking(false);
    m_project->setSetting(kMarks, written(marks));
}

void ShadowMarker::clear() {
    setPicking(false);
    m_project->clearSettings("shadow.");
}

void ShadowMarker::show() {
    SphereView* view = m_player->view();
    if (!view || (view->shown() && view->shown()->clip != m_player->clip())) return;
    const QVariantMap& settings = m_project->here().settings;
    view->setShadow(view->shown() ? shadowAt(shadowMarksOf(settings), shadowStrengthOf(settings), m_player->stabilizer().get(), view->shown()->frames.time)
                                  : ShadowSettings{});
}

}  // namespace e360
