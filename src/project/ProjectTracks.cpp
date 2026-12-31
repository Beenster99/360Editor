// The tracks of the timeline: what shows where several lie over each other, and keeping each of them in order.
#include "media/PhotoFile.h"
#include "project/Project.h"

#include <algorithm>
#include <cmath>
#include <set>

namespace e360 {

constexpr double kSliver = 0.01;  // seconds; less than this of a clip doesn't show between two others

static bool isPhoto(const QString& clip) { return isPhotoFile(std::filesystem::path(clip.toStdU16String())); }

// ---- What shows

const std::vector<Showing>& Project::shots() const {
    if (!m_shots) makeShots();
    return *m_shots;
}

void Project::makeShots() const {
    struct Piece { double from, to; int source; bool black; };
    const auto& all = m_state.sections;
    const int count = sectionCount(), onMain = mainCount();
    std::vector<Showing> out;
    m_under.clear();
    std::vector<double> starts, ends;
    double at = 0;
    bool known = true;
    for (int i = 0; i < count; ++i) {
        const double length = lengthOf(all[size_t(i)]);
        known = known && (length > 0 || !m_library.facts(all[size_t(i)].clip).error.isEmpty());
        starts.push_back(i < onMain ? at : all[size_t(i)].at);
        ends.push_back(starts.back() + length);
        at = i < onMain ? ends.back() : at;
    }
    const auto hidden = [&](int track) { const Track* t = trackOf(m_state.tracks, track); return t && t->hidden; };
    // Until all lengths are known nobody can say what lies over what.
    if (!known || (onMain == count && !hidden(kMainTrack))) {
        for (int i = 0; i < onMain; ++i) out.push_back({all[size_t(i)], i, starts[size_t(i)], ends[size_t(i)] - starts[size_t(i)], endOf(all[size_t(i)]), all[size_t(i)].trimStart, {}, {}});
    } else {
        std::vector<Piece> pieces;
        for (int i = 0; i < onMain; ++i)
            if (ends[size_t(i)] > starts[size_t(i)]) pieces.push_back({starts[size_t(i)], ends[size_t(i)], i, true});
        // From the bottom up, each covers what was there.
        for (auto t = m_state.tracks.rbegin(); t != m_state.tracks.rend(); ++t) {
            if (!holdsClips(t->kind) || t->hidden) continue;
            for (int i = 0; i < count; ++i) {
                const Section& s = all[size_t(i)];
                Piece top{starts[size_t(i)], ends[size_t(i)], i, false};
                if (s.onTrack != t->id || isEmpty(s) || top.to - top.from < kSliver) continue;
                std::vector<Piece> next;
                bool placed = false;
                for (const Piece& p : pieces) {
                    if (p.to <= top.from + kSliver) {
                        next.push_back(p);
                        next.back().to = std::min(p.to, top.from);
                        // A sliver goes to its neighbour, so that all still lies end to end.
                        if (p.to > top.from - kSliver) next.back().to = top.from;
                        continue;
                    }
                    if (p.from < top.from - kSliver) next.push_back({p.from, top.from, p.source, p.black});
                    if (!placed) next.push_back(top), placed = true;
                    if (p.to > top.to + kSliver) next.push_back({std::max(p.from, top.to), p.to, p.source, p.black});
                }
                if (!placed) next.push_back(top);
                pieces = std::move(next);
            }
        }
        for (size_t k = 1; k < pieces.size(); ++k) pieces[k].from = pieces[k - 1].to;
        for (const Piece& p : pieces) {
            const auto i = size_t(p.source);
            const Section& s = all[i];
            const Pace pace = paceOf(s);
            Showing shot{s, p.source, p.from, p.to - p.from, endOf(s), s.trimStart, {}, {}};
            const auto clip = [&](double t) { return std::max(0.0, pace.clip(s.trimStart + t - starts[i])); };
            if (std::abs(p.from - starts[i]) > 1e-6) {
                shot.section.trimStart = clip(p.from);
                shot.section.speed.start = pace.speedAt(shot.section.trimStart);
                shot.section.entrance = Blend::None;
            }
            if (std::abs(p.to - ends[i]) > 1e-6) {
                shot.section.trimEnd = shot.end = clip(p.to);
                shot.section.speed.end = pace.speedAt(shot.end);
            }
            if (p.black && !isEmpty(s)) {
                Section black = emptySpace(shot.end);
                black.trimStart = shot.section.trimStart;
                black.speed = shot.section.speed;
                black.id = s.id;
                shot.section = std::move(black);
            }
            out.push_back(std::move(shot));
        }
        // What is covered goes on being heard, unless its whole track is hidden.
        for (int i = 0; i < count; ++i) {
            const Section& s = all[size_t(i)];
            const double volume = volumeOf(s);
            if (isEmpty(s) || isPhoto(s.clip) || volume <= 0 || hidden(s.onTrack) || !m_library.facts(s.clip).hasAudio) continue;
            const Pace pace = paceOf(s);
            const auto add = [&](double from, double to) {
                if (to - from < kSliver) return;
                Music m;
                m.file = s.clip;
                m.link = -1;
                m.start = from;
                m.from = s.trimStart + from - starts[size_t(i)];
                m.seconds = to - from;
                m.volume = volume;
                m.fadeOut = 0;
                m.clean = cleaningOf(s);
                if (!s.speed.plain()) m.speed = s.speed, m.paceFrom = s.trimStart, m.paceTo = endOf(s);
                m_under.push_back(std::move(m));
            };
            double heard = starts[size_t(i)];
            for (const Showing& x : out) {
                if (x.source != i || isEmpty(x.section)) continue;
                add(heard, x.start);
                heard = x.start + x.length;
            }
            add(heard, ends[size_t(i)]);
        }
    }
    const size_t n = out.size();
    for (size_t k = 0; k < n; ++k) {
        const Section& s = out[k].section;
        Joint j{s.entrance, 0};
        if (k > 0) j.half = std::min({s.entranceSeconds / 2, out[k - 1].length / 2, out[k].length / 2});
        else if (j.kind == Blend::Black || j.kind == Blend::White) j.half = std::min(s.entranceSeconds, out[k].length / 2);
        if (j.kind == Blend::None || j.half < 0.01) continue;
        out[k].in = j;
        if (k > 0) out[k - 1].out = j;
    }
    if (n > 0)
        if (const double half = std::min(m_state.fadeOut, out[n - 1].length / 2); half >= 0.01) out[n - 1].out = {Blend::Black, half};
    m_shots = std::move(out);
}

Joint Project::joint(int i) const {
    const auto& all = shots();
    if (all.empty() || i < 0) return {};
    if (i >= sectionCount()) return all.back().out;
    for (const Showing& s : all)
        if (s.source == i) return s.section.trimStart == m_state.sections[size_t(i)].trimStart ? s.in : Joint{};
    return {};
}

// Which shot the picture on screen is part of. It is none when what the person looks at is covered there.
void Project::findShot(double clipTime) {
    m_shot = -1;
    if (previewing() || m_state.sections.empty()) return;
    const auto& all = shots();
    const Section& s = here();
    const double at = std::clamp(clipTime, s.trimStart, std::max(s.trimStart, endOf(s) - 1e-6));
    for (int k = 0; k < int(all.size()); ++k) {
        const Showing& x = all[size_t(k)];
        if (x.source != m_place.index) continue;
        if (m_shot < 0 && all.size() <= size_t(mainCount()) && sectionCount() == mainCount()) m_shot = k;  // each has just one
        // The times of frames are rounded.
        if (at >= x.section.trimStart - 1e-3 && at < x.end - 1e-3) m_shot = k;
    }
}

// After a change that may have covered what is on screen, or uncovered something: shows what the video now has there.
// True when it had to go somewhere.
bool Project::settle() {
    const bool was = m_shot >= 0;
    findShot(m_player->position());
    if (previewing() || m_state.sections.empty() || !m_player->loaded() || m_player->loading()) return false;
    const auto clip = std::filesystem::path(shown().clip.toStdU16String());
    if (m_shot >= 0 ? clip == m_player->file() : !was) return false;
    goToTimeline(now(), false, true);
    return true;
}

std::vector<Title> Project::titlesShown() const {
    std::vector<Title> out = m_state.titles;
    const auto place = [&](int id) { return std::find_if(m_state.tracks.begin(), m_state.tracks.end(), [&](const Track& t) { return t.id == id; }) - m_state.tracks.begin(); };
    for (Title& t : out) {
        const auto mine = place(t.track);
        if (mine < std::ssize(m_state.tracks) && m_state.tracks[size_t(mine)].hidden) {
            t.covered = {{-1e9, 1e9}};
            continue;
        }
        for (const Showing& s : shots())
            if (!isEmpty(s.section) && place(s.section.onTrack) < mine && s.start < t.end() && s.start + s.length > t.start) t.covered.push_back({s.start, s.start + s.length});
    }
    return out;
}

// ---- Keeping them in order

double Project::timelineLength() const {
    double main = 0, others = 0;
    for (const Section& s : m_state.sections) {
        if (s.onTrack == kMainTrack) main += lengthOf(s);
        else others = std::max(others, s.at + lengthOf(s));
    }
    // Space at the end of the main track reaches as far as the others, but for rounding.
    return std::abs(main - others) < 1e-6 ? main : std::max(main, others);
}

// The main track first, with empty spaces that lie together joined. The others after it, by track and time, none over another.
// Where they go on longer than the main track, it ends with empty space. The playhead stays with its section; true when that is gone
// or changed, and there is a new place to go to.
bool Project::arrange(ProjectState& s) {
    // Whoever adds a title or sound need not know which tracks there are.
    const auto place = [&](int& track, TrackKind kind) {
        if (const Track* t = trackOf(s.tracks, track); !t || t->kind != kind) track = freeTrack(s, kind);
    };
    for (Title& t : s.titles) place(t.track, TrackKind::Text);
    for (Music& m : s.music) place(m.track, TrackKind::Audio);
    auto& all = s.sections;
    int here = -1;  // the number of the section at the playhead
    bool moved = false, known = true;
    std::vector<Section> main, others;
    std::set<int> seen;
    for (size_t i = 0; i < all.size(); ++i) {
        Section& x = all[i];
        if (!seen.insert(x.id.value).second || x.id.value == 0) x.id = SectionId::fresh(), seen.insert(x.id.value);
        const bool current = !m_place.media && int(i) == m_place.index;
        if (current) here = x.id.value;
        if (isEmpty(x) && x.trimEnd < 0) x.trimEnd = x.trimStart + 1;
        if (x.onTrack != kMainTrack) {
            if (!isEmpty(x)) others.push_back(std::move(x));
            continue;
        }
        x.at = 0;
        if (isEmpty(x) && !main.empty() && isEmpty(main.back())) {
            // The playhead may be in either of the two.
            Section& space = main.back();
            if (current || here == space.id.value) moved = true, here = space.id.value;
            space.trimEnd += x.trimEnd - x.trimStart;
            continue;
        }
        known = known && (isEmpty(x) || lengthOf(x) > 0);
        main.push_back(std::move(x));
    }
    const auto order = [&](const Section& x) { return std::find_if(s.tracks.begin(), s.tracks.end(), [&](const Track& t) { return t.id == x.onTrack; }) - s.tracks.begin(); };
    std::erase_if(others, [&](const Section& x) { return order(x) == std::ssize(s.tracks); });
    std::stable_sort(others.begin(), others.end(), [&](const Section& a, const Section& b) { return order(a) != order(b) ? order(a) < order(b) : a.at < b.at; });
    double far = 0;
    for (size_t i = 0; i < others.size(); ++i) {
        Section& x = others[i];
        if (x.trimEnd < 0 && clipLength(x) > 0) x.trimEnd = clipLength(x);  // so that its place never depends on what is still being read
        x.at = std::max(0.0, x.at);
        if (i > 0 && others[i - 1].onTrack == x.onTrack) x.at = std::max(x.at, others[i - 1].at + lengthOf(others[i - 1]));
        far = std::max(far, x.at + lengthOf(x));
    }
    if (known) {
        const bool space = !main.empty() && isEmpty(main.back());
        double end = 0;
        for (size_t i = 0; i + (space ? 1 : 0) < main.size(); ++i) end += lengthOf(main[i]);
        const double room = far - end;
        if (room < kSliver) {
            if (space) main.pop_back();
        } else if (!space) {
            main.push_back(emptySpace(room));
        } else if (Section& last = main.back(); std::abs(last.trimEnd - last.trimStart - room) > 1e-6) {
            last.trimEnd = last.trimStart + room;
        }
    }
    all = std::move(main);
    all.insert(all.end(), std::make_move_iterator(others.begin()), std::make_move_iterator(others.end()));
    if (m_place.media) return false;
    if (all.empty()) {
        m_place = {true, 0};
        return true;
    }
    const auto it = std::find_if(all.begin(), all.end(), [&](const Section& x) { return x.id.value == here; });
    if (it == all.end()) moved = true;
    m_place.index = it != all.end() ? int(it - all.begin()) : std::clamp(m_place.index, 0, std::max(0, e360::mainCount(all) - 1));
    return moved;
}

// On the other tracks, a clip that is made shorter at its start keeps its end where it was.
void Project::keepEnds(const ProjectState& before) {
    for (Section& s : m_state.sections) {
        if (s.onTrack == kMainTrack) continue;
        const auto was = std::find_if(before.sections.begin(), before.sections.end(), [&](const Section& x) { return x.id.value == s.id.value; });
        if (was == before.sections.end() || was->onTrack != s.onTrack || was->at != s.at || was->trimStart == s.trimStart || was->clip != s.clip) continue;
        s.at = std::max(0.0, s.at + paceOf(*was).watched(s.trimStart) - was->trimStart);
    }
}

void Project::append(ProjectState& s, Section x) {
    auto end = s.sections.begin() + e360::mainCount(s.sections);
    if (end != s.sections.begin() && isEmpty(*(end - 1))) end = s.sections.erase(end - 1);
    x.onTrack = kMainTrack;
    x.at = 0;
    s.sections.insert(end, std::move(x));
}

// Where something of this length can go on one of the other tracks: where it is wanted, or as close to that as there is room (`after`: but no earlier).
double Project::fit(int track, double start, double length, int except, bool after) const {
    std::vector<std::pair<double, double>> taken;
    for (int i = mainCount(); i < sectionCount(); ++i)
        if (const Section& s = m_state.sections[size_t(i)]; s.onTrack == track && i != except) taken.push_back({s.at, s.at + lengthOf(s)});
    start = std::max(0.0, start);
    double best = -1, from = 0;
    const auto look = [&](double until) {
        if (until - from < length - 1e-6) return;
        const double at = std::clamp(start, from, std::max(from, until - length));
        if (after && at < start - 1e-6) return;
        if (best < 0 || std::abs(at - start) < std::abs(best - start)) best = at;
    };
    for (const auto& [a, b] : taken) {
        look(a);
        from = b;
    }
    look(1e12);
    return best;
}

int Project::freeTrack(ProjectState& s, TrackKind kind) const {
    // The lowest, where people begin.
    if (kind != TrackKind::Audio) {
        for (auto t = s.tracks.rbegin(); t != s.tracks.rend(); ++t)
            if (t->kind == kind && !t->locked && !t->hidden) return t->id;
    } else {
        for (const Track& t : s.tracks)
            if (t.kind == kind && !t.locked && !t.hidden) return t.id;
    }
    return e360::addTrack(s.tracks, kind);
}

QString Project::nameOf(const Track& t) {
    switch (t.kind) {
        case TrackKind::Video: return tr("Video %1").arg(t.number);
        case TrackKind::Photo: return tr("Photo %1").arg(t.number);
        case TrackKind::Text: return tr("Text %1").arg(t.number);
        case TrackKind::Audio: return tr("Audio %1").arg(t.number);
    }
    return {};
}

// The name of a locked track that is not as it was, or nothing. What the program found out about a clip may change.
QString Project::lockedChange(const ProjectState& before) const {
    const auto things = [](const ProjectState& s, int track) {
        ProjectState out;
        for (const Section& x : s.sections)
            if (x.onTrack == track) out.sections.push_back(x);
        while (!out.sections.empty() && isEmpty(out.sections.back())) out.sections.pop_back();  // it follows the other tracks
        for (const Title& x : s.titles)
            if (x.track == track) out.titles.push_back(x);
        for (const Music& x : s.music)
            if (x.track == track) out.music.push_back(x);
        return out;
    };
    for (const Track& t : before.tracks) {
        if (!t.locked) continue;
        const Track* now = trackOf(m_state.tracks, t.id);
        if (now && !now->locked) continue;
        const ProjectState a = things(before, t.id), b = things(m_state, t.id);
        if (!now || a.sections != b.sections || a.titles != b.titles || a.music != b.music) return nameOf(t);
    }
    return {};
}

// ---- What the person does with them

QString Project::trackName(int id) const {
    const Track* t = trackOf(m_state.tracks, id);
    return t ? nameOf(*t) : QString();
}

bool Project::trackTakes(int id, const QString& clip) const {
    const Track* t = trackOf(m_state.tracks, id);
    return t && !t->locked && (t->kind == TrackKind::Video || (t->kind == TrackKind::Photo && isPhoto(clip)));
}

QVariantList Project::makeTracks() const {
    QVariantList out;
    const auto words = titleRows(), sounds = soundLanes();
    for (const Track& t : m_state.tracks) {
        int lanes = 1;
        bool used = std::any_of(m_state.sections.begin(), m_state.sections.end(), [&](const Section& s) { return s.onTrack == t.id && !isEmpty(s); });
        for (size_t i = 0; i < words.size(); ++i)
            if (m_state.titles[i].track == t.id) lanes = std::max(lanes, words[i] + 1), used = true;
        for (size_t i = 0; i < sounds.size(); ++i)
            if (m_state.music[i].track == t.id) lanes = std::max(lanes, sounds[i] + 1), used = true;
        out << QVariantMap{{"id", t.id}, {"kind", int(t.kind)}, {"number", t.number}, {"name", trackName(t.id)}, {"hidden", t.hidden}, {"locked", t.locked}, {"main", t.id == kMainTrack}, {"lanes", lanes}, {"used", used}};
    }
    return out;
}

int Project::addTrack(int kind) {
    if (kind < 0 || kind >= kTrackKindCount) return 0;
    int id = 0;
    editAll({}, [&](ProjectState& s) { id = e360::addTrack(s.tracks, TrackKind(kind)); });
    return id;
}

void Project::removeTrack(int id) {
    if (id == kMainTrack || !trackOf(m_state.tracks, id)) return;
    const bool leaving = sectionIndex() >= 0 && here().onTrack == id;
    const double at = now();
    if (leaving) m_player->pause();
    const bool done = editAll({}, [&](ProjectState& s) {
        std::erase_if(s.tracks, [&](const Track& t) { return t.id == id; });
        std::erase_if(s.titles, [&](const Title& t) { return t.track == id; });
        std::erase_if(s.music, [&](const Music& m) { return m.track == id; });
        const int was = leaving ? 0 : m_place.media ? 0 : s.sections.empty() ? 0 : s.sections[size_t(m_place.index)].id.value;
        std::erase_if(s.sections, [&](const Section& x) { return x.onTrack == id; });
        if (std::all_of(s.sections.begin(), s.sections.end(), isEmpty)) s.sections.clear();
        if (m_place.media) return;
        const auto same = std::find_if(s.sections.begin(), s.sections.end(), [&](const Section& x) { return x.id.value == was; });
        m_place.index = same == s.sections.end() ? 0 : int(same - s.sections.begin());
    });
    if (!done) return;
    selectTitle(-1);
    selectMusic(-1);
    if (leaving && !previewing()) goToTimeline(std::min(at, timelineLength()), false, true);
    else if (leaving) arrive(here().trimStart);
}

void Project::moveTrack(int id, int to) {
    editAll({}, [&](ProjectState& s) {
        const auto from = std::find_if(s.tracks.begin(), s.tracks.end(), [&](const Track& t) { return t.id == id; });
        if (from == s.tracks.end()) return;
        const Track t = *from;
        s.tracks.erase(from);
        s.tracks.insert(s.tracks.begin() + std::clamp(to, 0, int(s.tracks.size())), t);
        std::stable_partition(s.tracks.begin(), s.tracks.end(), [](const Track& x) { return x.kind != TrackKind::Audio; });
    });
}

void Project::setTrackHidden(int id, bool on) {
    editAll({}, [&](ProjectState& s) { for (Track& t : s.tracks) if (t.id == id) t.hidden = on; });
}

void Project::setTrackLocked(int id, bool on) {
    editAll({}, [&](ProjectState& s) { for (Track& t : s.tracks) if (t.id == id) t.locked = on; });
}

}  // namespace e360
