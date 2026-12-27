// The titles of the timeline: choosing, changing and keeping them with their pictures.
#include "project/Project.h"

#include <algorithm>
#include <cmath>

namespace e360 {

constexpr double kShortestTitle = 0.2, kNewTitle = 4;

namespace {

// The row each title is drawn on, so that those that show together lie one above the other.
std::vector<int> lanesOf(const std::vector<Title>& titles) {
    std::vector<size_t> order(titles.size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = i;
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return titles[a].start < titles[b].start; });
    std::vector<double> until;
    std::vector<int> out(titles.size());
    for (size_t i : order) {
        const auto lane = std::find_if(until.begin(), until.end(), [&](double t) { return t <= titles[i].start + 1e-6; });
        out[i] = int(lane - until.begin());
        if (lane == until.end()) until.push_back(titles[i].end());
        else *lane = titles[i].end();
    }
    return out;
}

}  // namespace

QVariantList Project::titles() const {
    QVariantList out;
    const auto lanes = lanesOf(m_state.titles);
    for (size_t i = 0; i < m_state.titles.size(); ++i) {
        const Title& t = m_state.titles[i];
        out << QVariantMap{{"start", t.start}, {"seconds", t.seconds}, {"end", t.end()}, {"fade", t.fade}, {"text", t.text}, {"font", t.font},
                           {"size", t.size}, {"bold", t.bold}, {"italic", t.italic}, {"color", t.color}, {"align", t.align},
                           {"back", int(t.back)}, {"x", t.x}, {"y", t.y}, {"lane", lanes[i]}, {"box", titleBox(t, aspect())}};
    }
    return out;
}

int Project::titleLanes() const {
    int most = 0;
    for (int lane : lanesOf(m_state.titles)) most = std::max(most, lane + 1);
    return most;
}

void Project::selectTitle(int i) {
    i = i < 0 || i >= int(m_state.titles.size()) ? -1 : i;
    if (i == m_title) return;
    m_title = i;
    if (i >= 0) m_music = -1;
    m_lastEdit.clear();
    emit changed();
}

void Project::addTitle() {
    if (previewing() || m_state.sections.empty()) return;
    m_player->pause();
    const double whole = timelineLength();
    Title t;
    t.text = tr("Your title");
    t.start = whole - now() < 1 ? std::max(0.0, whole - kNewTitle) : now();
    t.seconds = std::max(kShortestTitle, std::min(kNewTitle, whole - t.start));
    editAll({}, [&](ProjectState& s) { s.titles.push_back(t); });
    selectTitle(int(m_state.titles.size()) - 1);
}

void Project::removeTitle(int i) {
    if (i < 0 || i >= int(m_state.titles.size())) return;
    editAll({}, [&](ProjectState& s) { s.titles.erase(s.titles.begin() + i); });
    selectTitle(-1);
}

void Project::setTitle(int i, const QVariantMap& v) {
    if (i < 0 || i >= int(m_state.titles.size())) return;
    editAll(QString("title %1 %2").arg(i).arg(v.keys().join(' ')), [&](ProjectState& s) {
        Title& t = s.titles[size_t(i)];
        const auto number = [&](const char* name, double was, double low, double high) { return std::clamp(v.value(name, was).toDouble(), low, high); };
        t.start = number("start", t.start, 0, std::max(0.0, timelineLength() - kShortestTitle));
        t.seconds = number("seconds", t.seconds, kShortestTitle, 3600);
        t.fade = number("fade", t.fade, 0, 5);
        t.size = number("size", t.size, 1, 50);
        t.x = number("x", t.x, 0, 1);
        t.y = number("y", t.y, 0, 1);
        // Setting its lines another way leaves the title where it is.
        const QRectF box = titleBox(t, aspect());
        const int align = t.align;
        t.align = std::clamp(v.value("align", t.align).toInt(), -1, 1);
        if (t.align != align && !v.contains("x")) t.x = std::clamp(box.left() + box.width() * (t.align + 1) / 2, 0.0, 1.0);
        t.back = TitleBack(std::clamp(v.value("back", int(t.back)).toInt(), 0, kTitleBackCount - 1));
        t.text = v.value("text", t.text).toString();
        t.font = v.value("font", t.font).toString();
        t.bold = v.value("bold", t.bold).toBool();
        t.italic = v.value("italic", t.italic).toBool();
        if (const auto c = v.value("color", t.color).value<QColor>(); c.isValid()) t.color = c;
    });
}

// When sections move or change length, a title stays with the picture it was put on.
void Project::carryTitles(const ProjectState& before) {
    if (m_state.titles.empty() || before.titles != m_state.titles || m_state.sections.empty()) return;
    const auto known = [&](const Section& s) { return clipLength(s) > 0; };
    if (!std::all_of(before.sections.begin(), before.sections.end(), known) || !std::all_of(m_state.sections.begin(), m_state.sections.end(), known)) return;
    for (Title& t : m_state.titles) {
        double start = 0;
        for (const Section& was : before.sections) {
            const double length = lengthOf(was);
            if (t.start >= start + length - 1e-6 && &was != &before.sections.back()) {
                start += length;
                continue;
            }
            const auto now = std::find_if(m_state.sections.begin(), m_state.sections.end(), [&](const Section& s) { return s.id.value == was.id.value; });
            // Where a section was taken out, its titles stay where they are.
            if (now != m_state.sections.end())
                t.start = startOf(int(now - m_state.sections.begin())) + std::max(0.0, paceOf(*now).watched(paceOf(was).clip(was.trimStart + t.start - start)) - now->trimStart);
            break;
        }
        t.start = std::clamp(t.start, 0.0, std::max(0.0, timelineLength() - kShortestTitle));
    }
}

}  // namespace e360
