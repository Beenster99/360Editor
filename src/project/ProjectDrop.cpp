// Dragging on the timeline: where something would land, and putting it there. Also the empty space that this can leave.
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
    const int n = sectionCount();
    snap = std::max(snap, kShortestSpace);
    std::vector<double> starts{0};
    for (const Section& s : all) starts.push_back(starts.back() + lengthOf(s));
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

QVariantMap Project::dropSpot(int section, int media, double pointer, double start, double snap) const {
    double length = 0;
    if (section >= 0 && section < sectionCount()) length = lengthOf(m_state.sections[size_t(section)]);
    else if (media >= 0 && media < mediaCount()) length = lengthOf(newSection(media));
    if (length <= 0) return {};
    const Landing l = landing(section, length, pointer, start, snap);
    return {{"at", l.at}, {"length", length}, {"between", l.between}, {"stays", l.stays}};
}

void Project::land(ProjectState& s, const Landing& l, int from, Section dropped) {
    std::vector<Section> out;
    const auto space = [&](double seconds) { if (seconds > 0) out.push_back(emptySpace(seconds)); };
    const int n = int(s.sections.size());
    for (int i = 0; i <= n; ++i) {
        if (i == l.first) {
            space(l.before);
            out.push_back(std::move(dropped));
            space(l.after);
        }
        if (i < n && i != from && (i < l.first || i >= l.last)) out.push_back(std::move(s.sections[size_t(i)]));
    }
    s.sections = std::move(out);
}

void Project::dropSection(int from, double pointer, double start, double snap) {
    if (from < 0 || from >= sectionCount() || isEmpty(m_state.sections[size_t(from)])) return;
    const Section moved = m_state.sections[size_t(from)];
    const Landing l = landing(from, lengthOf(moved), pointer, start, snap);
    if (l.stays) return;
    m_player->pause();
    const int here = m_place.media || m_state.sections.empty() ? 0 : m_state.sections[size_t(m_place.index)].id.value;
    editAll({}, [&](ProjectState& s) {
        land(s, l, from, moved);
        if (m_place.media) return;
        // The playhead stays with its picture. Empty space may have gone from under it; then it goes along with what was moved.
        const auto at = [&](int id) { return std::find_if(s.sections.begin(), s.sections.end(), [&](const Section& x) { return x.id.value == id; }); };
        const auto same = at(here);
        m_place.index = int((same != s.sections.end() ? same : at(moved.id.value)) - s.sections.begin());
    });
}

int Project::dropMedia(int media, double pointer, double start, double snap) {
    if (media < 0 || media >= mediaCount() || !m_library.facts(m_state.media[size_t(media)].clip).usable()) return -1;
    Section added = newSection(media);
    const int id = added.id.value;
    const Landing l = landing(-1, lengthOf(added), pointer, start, snap);
    m_player->pause();
    const int here = m_place.media || m_state.sections.empty() ? 0 : m_state.sections[size_t(m_place.index)].id.value;
    const auto indexOf = [&](const ProjectState& s, int of) {
        const auto it = std::find_if(s.sections.begin(), s.sections.end(), [&](const Section& x) { return x.id.value == of; });
        return it == s.sections.end() ? -1 : int(it - s.sections.begin());
    };
    editAll({}, [&](ProjectState& s) {
        land(s, l, -1, std::move(added));
        if (m_place.media) return;
        const int same = indexOf(s, here);
        m_place.index = same >= 0 ? same : indexOf(s, id);
    });
    return indexOf(m_state, id);
}

void Project::dropMusic(const QUrl& file, double seconds) {
    if (m_state.sections.empty() || file.toLocalFile().isEmpty()) return;
    Music m;
    m.file = file.toLocalFile();
    m.start = std::clamp(seconds, 0.0, std::max(0.0, timelineLength() - 0.2));
    addSound(m);
}

// Joins empty spaces that have come to lie together, and drops one at the very end, where it would be nothing. The playhead
// stays with its section; true when that is gone or changed, and there is a new place to go to.
bool Project::tidySpaces(ProjectState& s) {
    auto& all = s.sections;
    if (std::none_of(all.begin(), all.end(), isEmpty)) return false;
    std::vector<Section> out;
    int here = m_place.index;
    bool moved = false;
    for (size_t i = 0; i < all.size(); ++i) {
        const bool current = !m_place.media && int(i) == m_place.index;
        if (isEmpty(all[i]) && all[i].trimEnd < 0) all[i].trimEnd = all[i].trimStart + 1;
        if (isEmpty(all[i]) && !out.empty() && isEmpty(out.back())) {
            // The playhead may be in either of the two.
            if (current || (!m_place.media && here == int(out.size()) - 1)) moved = true;
            Section& space = out.back();
            space.trimEnd += all[i].trimEnd - all[i].trimStart;
            if (current) here = int(out.size()) - 1;
            continue;
        }
        if (current) here = int(out.size());
        out.push_back(std::move(all[i]));
    }
    while (!out.empty() && isEmpty(out.back())) out.pop_back();
    all = std::move(out);
    if (m_place.media) return false;
    if (all.empty()) {
        m_place = {true, 0};
        return true;
    }
    if (here >= int(all.size())) {
        here = int(all.size()) - 1;
        moved = true;
    }
    m_place.index = here;
    return moved;
}

}  // namespace e360
