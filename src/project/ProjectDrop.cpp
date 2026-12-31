// Dragging on the timeline: where something would land, and putting it there.
#include "project/Project.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace e360 {

constexpr double kShortestSpace = 0.05;  // seconds; less than this is not a gap but a slip of the mouse

// Where a clip of `length` seconds lands when it is let go with the mouse at `pointer` and its own start at `start`.
// `from` is the section that is being moved, or -1 for something new.
Project::Landing Project::landing(int from, double length, double pointer, double start, double snap) const {
    const auto& all = m_state.sections;
    const int n = mainCount();
    snap = std::max(snap, kShortestSpace);
    std::vector<double> starts{0};
    for (int i = 0; i < n; ++i) starts.push_back(starts.back() + lengthOf(all[size_t(i)]));
    // What is being moved leaves its own place free.
    const auto free = [&](int i) { return i == from || isEmpty(all[size_t(i)]); };
    int i = 0;
    while (i < n && pointer >= starts[size_t(i) + 1]) ++i;
    Landing l;
    if (i < n && !free(i)) {
        // On another clip: before or after it, whichever is nearer. The rest makes room.
        const bool before = pointer < (starts[size_t(i)] + starts[size_t(i) + 1]) / 2;
        l.first = l.last = before ? i : i + 1;
        l.at = starts[size_t(l.first)];
        l.between = true;
        l.stays = from >= 0 && (l.first == from || l.first == from + 1);
        return l;
    }
    // In empty space, or past the end: right there.
    l.first = l.last = i;
    while (l.first > 0 && free(l.first - 1)) --l.first;
    while (l.last < n && free(l.last)) ++l.last;
    const bool open = l.last == n, own = from >= l.first && from < l.last;
    const double room = open ? 1e9 : starts[size_t(l.last)] - starts[size_t(l.first)];
    l.before = std::max(0.0, start - starts[size_t(l.first)]);
    if (l.before < snap) l.before = 0;
    if (own || room >= length) {
        // It fits, so what comes after stays where it is.
        if (room - l.before - length < snap) l.before = std::max(0.0, room - length);
        l.after = open ? 0 : std::max(0.0, room - l.before - length);
    } else if (room - l.before < snap) {
        l.before = room;
    }
    if (l.after < kShortestSpace) l.after = 0;
    l.at = starts[size_t(l.first)] + l.before;
    l.stays = own && std::abs(l.at - starts[size_t(from)]) < 1e-6;
    return l;
}

QVariantMap Project::dropSpot(int section, int media, double pointer, double start, double snap, int track) const {
    double length = 0;
    if (section >= 0 && section < sectionCount()) length = lengthOf(m_state.sections[size_t(section)]);
    else if (media >= 0 && media < mediaCount()) length = lengthOf(newSection(media));
    if (length <= 0) return {};
    const QString clip = section >= 0 ? m_state.sections[size_t(section)].clip : m_state.media[size_t(media)].clip;
    if (!trackTakes(track, clip) || (section >= 0 && isLocked(m_state, m_state.sections[size_t(section)].onTrack))) return {};
    if (track != kMainTrack) {
        const bool own = section >= 0 && m_state.sections[size_t(section)].onTrack == track;
        const double at = fit(track, start, length, section);
        return {{"at", at}, {"length", length}, {"between", false}, {"stays", own && std::abs(at - startOf(section)) < 1e-6}, {"track", track}};
    }
    const Landing l = landing(section < mainCount() ? section : -1, length, pointer, start, snap);
    return {{"at", l.at}, {"length", length}, {"between", l.between}, {"stays", l.stays}, {"track", track}};
}

void Project::land(ProjectState& s, const Landing& l, int from, Section dropped) {
    std::vector<Section> out;
    dropped.onTrack = kMainTrack;
    dropped.at = 0;
    const auto space = [&](double seconds) { if (seconds > 0) out.push_back(emptySpace(seconds)); };
    const int n = e360::mainCount(s.sections);
    for (int i = 0; i <= n; ++i) {
        if (i == l.first) {
            space(l.before);
            out.push_back(std::move(dropped));
            space(l.after);
        }
        if (i < n && i != from && (i < l.first || i >= l.last)) out.push_back(std::move(s.sections[size_t(i)]));
    }
    for (int i = n; i < int(s.sections.size()); ++i)
        if (i != from) out.push_back(std::move(s.sections[size_t(i)]));
    s.sections = std::move(out);
}

static int indexOf(const ProjectState& s, int id) {
    const auto it = std::find_if(s.sections.begin(), s.sections.end(), [&](const Section& x) { return x.id.value == id; });
    return it == s.sections.end() ? -1 : int(it - s.sections.begin());
}

void Project::dropSection(int from, double pointer, double start, double snap, int track) {
    if (from < 0 || from >= sectionCount() || isEmpty(m_state.sections[size_t(from)])) return;
    Section moved = m_state.sections[size_t(from)];
    if (track != moved.onTrack && !trackTakes(track, moved.clip)) return;
    const bool wasMain = from < mainCount();
    const QVariantMap spot = dropSpot(from, -1, pointer, start, snap, track);
    if (spot.isEmpty() || spot["stays"].toBool()) return;
    m_player->pause();
    const int here = m_place.media || m_state.sections.empty() ? 0 : m_state.sections[size_t(m_place.index)].id.value;
    editAll({}, [&](ProjectState& s) {
        if (track == kMainTrack) {
            land(s, landing(wasMain ? from : -1, lengthOf(moved), pointer, start, snap), from, moved);
        } else {
            const double length = lengthOf(moved);
            moved.onTrack = track;
            moved.at = spot["at"].toDouble();
            if (moved.trimEnd < 0) moved.trimEnd = endOf(moved);
            // Taken up from the main track it leaves its place empty, so that all else stays where it is.
            if (wasMain) s.sections[size_t(from)] = emptySpace(length);
            else s.sections.erase(s.sections.begin() + from);
            s.sections.push_back(moved);
        }
        if (m_place.media) return;
        // The playhead stays with its picture. Empty space may have gone from under it; then it goes along with what was moved.
        const int same = indexOf(s, here);
        m_place.index = same >= 0 ? same : indexOf(s, moved.id.value);
    });
}

int Project::dropMedia(int media, double pointer, double start, double snap, int track) {
    if (media < 0 || media >= mediaCount() || !m_library.facts(m_state.media[size_t(media)].clip).usable()) return -1;
    Section added = newSection(media);
    if (!trackTakes(track, added.clip)) {
        if (const Track* t = trackOf(m_state.tracks, track); t && t->locked) emit refused(trackName(track));
        return -1;
    }
    const int id = added.id.value;
    m_player->pause();
    const int here = m_place.media || m_state.sections.empty() ? 0 : m_state.sections[size_t(m_place.index)].id.value;
    editAll({}, [&](ProjectState& s) {
        if (track == kMainTrack) {
            const Landing l = landing(-1, lengthOf(added), pointer, start, snap);
            land(s, l, -1, std::move(added));
        } else {
            added.onTrack = track;
            added.at = fit(track, start, lengthOf(added), -1);
            s.sections.push_back(std::move(added));
        }
        if (m_place.media) return;
        const int same = indexOf(s, here);
        m_place.index = same >= 0 ? same : indexOf(s, id);
    });
    return indexOf(m_state, id);
}

void Project::dropMusic(const QUrl& file, double seconds, int track) {
    if (m_state.sections.empty() || file.toLocalFile().isEmpty()) return;
    Music m;
    m.file = file.toLocalFile();
    m.start = std::clamp(seconds, 0.0, std::max(0.0, timelineLength() - 0.2));
    m.track = track;
    addSound(m);
}

}  // namespace e360
