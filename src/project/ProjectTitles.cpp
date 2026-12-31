// The titles of the timeline: choosing, changing and keeping them with their pictures.
#include "project/Project.h"

#include <algorithm>
#include <cmath>
#include <map>

namespace e360 {

constexpr double kShortestTitle = 0.2, kNewTitle = 4;

std::vector<int> rowsOf(const std::vector<Lying>& things) {
    std::vector<size_t> order(things.size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = i;
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return things[a].from < things[b].from; });
    std::map<int, std::vector<double>> tracks;
    std::vector<int> out(things.size());
    for (size_t i : order) {
        auto& until = tracks[things[i].track];
        const auto row = std::find_if(until.begin(), until.end(), [&](double t) { return t <= things[i].from + 1e-6; });
        out[i] = int(row - until.begin());
        if (row == until.end()) until.push_back(things[i].to);
        else *row = things[i].to;
    }
    return out;
}

std::vector<int> Project::titleRows() const {
    std::vector<Lying> all;
    for (const Title& t : m_state.titles) all.push_back({t.track, t.start, t.end()});
    return rowsOf(all);
}

QVariantList Project::makeTitles() const {
    QVariantList out;
    const auto lanes = titleRows();
    for (size_t i = 0; i < m_state.titles.size(); ++i) {
        const Title& t = m_state.titles[i];
        QVariantMap m = titleLooks(t, aspect());
        m.insert(QVariantMap{{"start", t.start}, {"seconds", t.seconds}, {"end", t.end()}, {"fade", t.fade}, {"lane", lanes[i]}, {"track", t.track}, {"label", t.label}});
        out << m;
    }
    return out;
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
    editAll({}, [&](ProjectState& s) {
        t.track = freeTrack(s, TrackKind::Text);
        s.titles.push_back(t);
    });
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
        if (const Track* to = trackOf(s.tracks, v.value("track", 0).toInt()); to && to->kind == TrackKind::Text && !to->locked) t.track = to->id;
        setTitleLooks(t, v, aspect());
    });
}

// When sections move or change length, titles and chapters stay with the picture they were put on, and the sound of a clip
// with the picture it was split from, as far from it as the person put it.
void Project::carryAlong(const ProjectState& before) {
    const bool titles = !m_state.titles.empty() && before.titles == m_state.titles, chapters = !m_state.chapters.empty() && before.chapters == m_state.chapters;
    const bool sounds = before.music == m_state.music && std::any_of(before.music.begin(), before.music.end(), [](const Music& m) { return m.link > 0; });
    const int wasMain = e360::mainCount(before.sections);
    // Clips on other tracks that this change left alone.
    const auto stood = [&](const Section& s) {
        return s.onTrack != kMainTrack && !isLocked(m_state, s.onTrack) &&
               std::any_of(before.sections.begin() + wasMain, before.sections.end(), [&](const Section& x) { return x.id.value == s.id.value && x == s; });
    };
    const bool clips = !std::equal(before.sections.begin(), before.sections.begin() + wasMain, m_state.sections.begin(), m_state.sections.begin() + mainCount()) ||
                       !std::equal(before.sections.begin(), before.sections.begin() + wasMain, m_state.sections.begin(), m_state.sections.begin() + mainCount(), [](const Section& a, const Section& b) { return a.id.value == b.id.value; });
    if ((!titles && !chapters && !sounds && !clips) || m_state.sections.empty()) return;
    const auto known = [&](const Section& s) { return clipLength(s) > 0; };
    if (!std::all_of(before.sections.begin(), before.sections.end(), known) || !std::all_of(m_state.sections.begin(), m_state.sections.end(), known)) return;
    const auto carried = [&](double at) {
        double start = 0;
        for (int i = 0; i < wasMain; ++i) {
            const Section& was = before.sections[size_t(i)];
            const double length = lengthOf(was);
            if (at >= start + length - 1e-6 && i + 1 < wasMain) {
                start += length;
                continue;
            }
            const auto now = std::find_if(m_state.sections.begin(), m_state.sections.end(), [&](const Section& s) { return s.id.value == was.id.value; });
            // Where a section was taken out, what lay on it stays where it is.
            if (now != m_state.sections.end() && now->onTrack == kMainTrack)
                at = startOf(int(now - m_state.sections.begin())) + std::max(0.0, paceOf(*now).watched(paceOf(was).clip(was.trimStart + at - start)) - now->trimStart);
            break;
        }
        return at;
    };
    if (sounds) {
        for (Music& m : m_state.music) {
            if (!m.link || isLocked(m_state, m.track)) continue;
            // Of the sections it belongs to that are still there, the one it lay closest to.
            double least = 1e18, start = 0, to = m.start;
            for (const Section& was : before.sections) {
                const double from = was.onTrack == kMainTrack ? start : was.at, length = lengthOf(was), off = std::max({from - m.start, m.start - (from + length - 1e-6), 0.0});
                if (was.onTrack == kMainTrack) start += length;
                if (soundLink(was) != m.link || off >= least) continue;
                const auto now = std::find_if(m_state.sections.begin(), m_state.sections.end(), [&](const Section& s) { return s.id.value == was.id.value; });
                if (now == m_state.sections.end()) continue;
                least = off;
                to = startOf(int(now - m_state.sections.begin())) + paceOf(*now).watched(paceOf(was).clip(was.trimStart + m.start - from)) - now->trimStart;
            }
            if (std::abs(to - m.start) > 1e-9) m.start = to;
        }
    }
    if (clips)
        for (Section& s : m_state.sections)
            if (stood(s)) s.at = std::max(0.0, carried(s.at));
    if (titles)
        for (Title& t : m_state.titles)
            if (!isLocked(m_state, t.track)) t.start = std::clamp(carried(t.start), 0.0, std::max(0.0, timelineLength() - kShortestTitle));
    if (chapters) {
        // The one at the very start stands for the start of the video, whatever is there.
        for (Chapter& c : m_state.chapters)
            if (c.start > 0) c.start = std::clamp(carried(c.start), 0.0, timelineLength());
        std::stable_sort(m_state.chapters.begin(), m_state.chapters.end(), [](const Chapter& a, const Chapter& b) { return a.start < b.start; });
    }
}

}  // namespace e360
