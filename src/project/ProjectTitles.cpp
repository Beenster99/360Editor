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

QVariantList Project::makeTitles() const {
    QVariantList out;
    const auto lanes = lanesOf(m_state.titles);
    for (size_t i = 0; i < m_state.titles.size(); ++i) {
        const Title& t = m_state.titles[i];
        QVariantMap m = titleLooks(t, aspect());
        m.insert(QVariantMap{{"start", t.start}, {"seconds", t.seconds}, {"end", t.end()}, {"fade", t.fade}, {"lane", lanes[i]}, {"label", t.label}});
        out << m;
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
        setTitleLooks(t, v, aspect());
    });
}

// When sections move or change length, titles and chapters stay with the picture they were put on, and the sound of a clip
// with the picture it was split from, as far from it as the person put it.
void Project::carryAlong(const ProjectState& before) {
    const bool titles = !m_state.titles.empty() && before.titles == m_state.titles, chapters = !m_state.chapters.empty() && before.chapters == m_state.chapters;
    const bool sounds = before.music == m_state.music && std::any_of(before.music.begin(), before.music.end(), [](const Music& m) { return m.link > 0; });
    if ((!titles && !chapters && !sounds) || m_state.sections.empty()) return;
    const auto known = [&](const Section& s) { return clipLength(s) > 0; };
    if (!std::all_of(before.sections.begin(), before.sections.end(), known) || !std::all_of(m_state.sections.begin(), m_state.sections.end(), known)) return;
    const auto carried = [&](double at) {
        double start = 0;
        for (const Section& was : before.sections) {
            const double length = lengthOf(was);
            if (at >= start + length - 1e-6 && &was != &before.sections.back()) {
                start += length;
                continue;
            }
            const auto now = std::find_if(m_state.sections.begin(), m_state.sections.end(), [&](const Section& s) { return s.id.value == was.id.value; });
            // Where a section was taken out, what lay on it stays where it is.
            if (now != m_state.sections.end())
                at = startOf(int(now - m_state.sections.begin())) + std::max(0.0, paceOf(*now).watched(paceOf(was).clip(was.trimStart + at - start)) - now->trimStart);
            break;
        }
        return at;
    };
    if (sounds) {
        for (Music& m : m_state.music) {
            if (!m.link) continue;
            // Of the sections it belongs to that are still there, the one it lay closest to.
            double least = 1e18, start = 0, to = m.start;
            for (const Section& was : before.sections) {
                const double from = start, length = lengthOf(was), off = std::max({from - m.start, m.start - (from + length - 1e-6), 0.0});
                start += length;
                if (soundLink(was) != m.link || off >= least) continue;
                const auto now = std::find_if(m_state.sections.begin(), m_state.sections.end(), [&](const Section& s) { return s.id.value == was.id.value; });
                if (now == m_state.sections.end()) continue;
                least = off;
                to = startOf(int(now - m_state.sections.begin())) + paceOf(*now).watched(paceOf(was).clip(was.trimStart + m.start - from)) - now->trimStart;
            }
            if (std::abs(to - m.start) > 1e-9) m.start = to;
        }
    }
    if (titles)
        for (Title& t : m_state.titles) t.start = std::clamp(carried(t.start), 0.0, std::max(0.0, timelineLength() - kShortestTitle));
    if (chapters) {
        // The one at the very start stands for the start of the video, whatever is there.
        for (Chapter& c : m_state.chapters)
            if (c.start > 0) c.start = std::clamp(carried(c.start), 0.0, timelineLength());
        std::stable_sort(m_state.chapters.begin(), m_state.chapters.end(), [](const Chapter& a, const Chapter& b) { return a.start < b.start; });
    }
}

}  // namespace e360
