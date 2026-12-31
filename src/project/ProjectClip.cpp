// What the cut tool and the menus on the timeline do to one thing there: cut it at any moment, copy it, change how long it
// lasts, give it a colour, and take its file out of the project. `what` is "section", "title" or "music", which also is the
// sound that was split from a clip.
#include "project/Project.h"

#include <algorithm>
#include <cmath>

namespace e360 {

constexpr double kShortestStrip = 0.2;  // seconds of a title or music

// ---- Cutting

// The moment of the clip where a cut at `seconds` of the timeline falls: between two frames, or -1 where there is nothing to cut.
double Project::cutTime(int i, double seconds) const {
    if (i < 0 || i >= sectionCount()) return -1;
    const Section& s = m_state.sections[size_t(i)];
    if (isEmpty(s) || clipLength(s) <= 0) return -1;
    const double fps = m_library.facts(s.clip).fps, step = fps > 0 ? 1 / fps : 1.0 / 30;
    const double at = std::round(paceOf(s).clip(s.trimStart + seconds - startOf(i)) / step) * step;
    return at > s.trimStart + 0.5 * step && at < endOf(s) - 0.5 * step ? at : -1;
}

void Project::splitSection(int i, double at) {
    m_player->pause();
    const bool after = sectionIndex() == i && m_player->position() > at - 0.25 * frame();
    editAll({}, [&](ProjectState& s) {
        // Both halves keep every keyframe, so the camera moves just as before.
        const Section whole = s.sections[size_t(i)];
        const double middle = paceOf(whole).speedAt(at);  // a speed that changes goes on as it did
        s.sections[size_t(i)].speed.end = middle;
        s.sections[size_t(i)].trimEnd = at;
        Section& rest = *s.sections.insert(s.sections.begin() + i + 1, whole);
        rest.speed.start = middle;
        rest.trimStart = at;
        if (whole.onTrack != kMainTrack) rest.at = whole.at + lengthOf(s.sections[size_t(i)]);
        rest.id = SectionId::fresh();
        rest.entrance = Blend::None;
        if (!m_place.media && (m_place.index > i || after)) ++m_place.index;
    });
}

bool Project::canCutAt(const QString& what, int i, double seconds) const {
    if (previewing()) return false;
    if (what == "section") return cutTime(i, seconds) >= 0;
    if (what == "music") return canCutMusic(i, seconds);
    if (what != "title" || i < 0 || i >= int(m_state.titles.size())) return false;
    const Title& t = m_state.titles[size_t(i)];
    return seconds > t.start + kShortestStrip && seconds < t.end() - kShortestStrip;
}

void Project::cutAt(const QString& what, int i, double seconds) {
    if (!canCutAt(what, i, seconds)) return;
    if (what == "section") return splitSection(i, cutTime(i, seconds));
    if (what == "music") return cutMusic(i, seconds);
    editAll({}, [&](ProjectState& s) {
        Title& t = s.titles[size_t(i)];
        Title rest = t;
        rest.start = seconds;
        rest.seconds = t.end() - seconds;
        t.seconds = seconds - t.start;
        s.titles.insert(s.titles.begin() + i + 1, rest);
    });
    selectTitle(-1);
}

// ---- Cut, copy and paste

bool Project::copy(const QString& what, int i) {
    if (previewing() || i < 0) return false;
    Copied c;
    if (what == "section" && i < sectionCount() && !isEmpty(m_state.sections[size_t(i)])) {
        const Section& s = m_state.sections[size_t(i)];
        c.section = s;
        c.length = lengthOf(s);
        // Sound that was split from it comes along, as far as it belongs to this part of the clip.
        if (const int link = soundLink(s)) {
            const bool shared = isShared(link);
            const double start = startOf(i), end = start + c.length;
            for (Music m : m_state.music) {
                if (m.link != link) continue;
                if (shared) {
                    const double from = std::max(m.start, start), to = std::min(m.start + m.seconds, end);
                    if (to - from < kShortestStrip) continue;
                    m.from += from - m.start;
                    m.start = from;
                    m.seconds = to - from;
                }
                m.start -= start;
                c.sounds.push_back(m);
            }
        }
    } else if (what == "title" && i < int(m_state.titles.size())) {
        c.title = m_state.titles[size_t(i)];
    } else if (what == "music" && i < int(m_state.music.size())) {
        c.sounds.push_back(m_state.music[size_t(i)]);
    } else {
        return false;
    }
    m_copied = std::move(c);
    emit changed();
    return true;
}

bool Project::isShared(int link) const {
    return std::count_if(m_state.sections.begin(), m_state.sections.end(), [&](const Section& s) { return soundLink(s) == link; }) > 1;
}

void Project::cut(const QString& what, int i) {
    if (!copy(what, i)) return;
    if (what == "section" && isLocked(m_state.tracks, m_state.sections[size_t(i)].onTrack)) return void(emit refused(trackName(m_state.sections[size_t(i)].onTrack)));
    if (what == "title") return removeTitle(i);
    if (what == "music") return removeMusic(i);
    // Two steps, because what lies on the timeline moves along with the sections only while it is not itself changed. One undo.
    const QString name = QString("cut %1").arg(SectionId::fresh().value);
    if (const int link = soundLink(m_state.sections[size_t(i)]); link && !isShared(link))
        editAll(name, [&](ProjectState& s) { std::erase_if(s.music, [&](const Music& m) { return m.link == link; }); });
    takeOut(i, name);
}

bool Project::canPaste() const {
    if (m_copied.section) return !previewing() || (m_state.sections.empty() && !m_state.media.empty());
    return (m_copied.title || !m_copied.sounds.empty()) && !previewing() && !m_state.sections.empty();
}

void Project::paste() {
    if (!canPaste()) return;
    m_player->pause();
    const double at = previewing() ? 0 : now();
    const auto freshLink = [&] {
        int link = 1;
        for (const Section& s : m_state.sections) link = std::max(link, soundLink(s) + 1);
        for (const Music& m : m_state.music) link = std::max(link, m.link + 1);
        return link;
    };
    if (m_copied.title) {
        Title t = *m_copied.title;
        t.start = std::min(at, std::max(0.0, timelineLength() - kShortestStrip));
        editAll({}, [&](ProjectState& s) {
            const Track* own = trackOf(s.tracks, t.track);
            if (!own || own->kind != TrackKind::Text || own->locked) t.track = freeTrack(s, TrackKind::Text);
            s.titles.push_back(t);
        });
        return selectTitle(int(m_state.titles.size()) - 1);
    }
    if (!m_copied.section) {
        Music m = m_copied.sounds.front();
        m.start = std::min(at, std::max(0.0, timelineLength() - kShortestStrip));
        if (m.link) m.link = freshLink();
        if (isLocked(m_state.tracks, m.track)) m.track = 0;
        return addSound(m);
    }
    Section added = *m_copied.section;
    added.id = SectionId::fresh();
    added.entrance = Blend::None;
    // Without its own sound beside it, the sound is in the clip again.
    const int link = m_copied.sounds.empty() ? 0 : freshLink();
    if (link) added.settings["soundLink"] = link;
    else added.settings.remove("soundLink");
    const int id = added.id.value;
    const QString name = QString("paste %1").arg(id);
    // Back to the track it came from, at the playhead or as soon after it as there is room. Otherwise to the main one.
    added.at = 0;
    if (!trackTakes(added.onTrack, added.clip)) added.onTrack = kMainTrack;
    const bool main = added.onTrack == kMainTrack;
    const Landing l = landing(-1, m_copied.length, at, at, 0.25);
    if (!main) added.at = fit(added.onTrack, at, m_copied.length, -1, true);
    const double start = main ? l.at : added.at;
    editAll(name, [&](ProjectState& s) {
        // It may come from another project.
        if (std::none_of(s.media.begin(), s.media.end(), [&](const Section& m) { return m.clip == added.clip; })) {
            Section m;
            m.clip = added.clip;
            m.lensSwapped = added.lensSwapped;
            s.media.push_back(m);
        }
        if (m_place.media) {
            s.sections.push_back(added);
            return;
        }
        const int here = s.sections[size_t(m_place.index)].id.value;
        if (main) land(s, l, -1, added);
        else s.sections.push_back(added);
        const auto same = std::find_if(s.sections.begin(), s.sections.end(), [&](const Section& x) { return x.id.value == here; });
        m_place.index = same == s.sections.end() ? 0 : int(same - s.sections.begin());
    });
    if (link)
        editAll(name, [&](ProjectState& s) {
            for (Music m : m_copied.sounds) {
                m.link = link;
                m.start += start;
                if (const Track* own = trackOf(s.tracks, m.track); !own || own->kind != TrackKind::Audio || own->locked) m.track = freeTrack(s, TrackKind::Audio);
                s.music.push_back(m);
            }
        });
    const auto it = std::find_if(m_state.sections.begin(), m_state.sections.end(), [&](const Section& x) { return x.id.value == id; });
    if (it == m_state.sections.end()) return;
    const int now = int(it - m_state.sections.begin());
    goToSection(now, startOf(now));
}

// ---- How long it lasts

double Project::lengthOfThing(const QString& what, int i) const {
    if (i < 0) return 0;
    if (what == "section" && i < sectionCount()) return lengthOf(m_state.sections[size_t(i)]);
    if (what == "title" && i < int(m_state.titles.size())) return m_state.titles[size_t(i)].seconds;
    if (what == "music" && i < int(m_state.music.size())) return musicLength(m_state.music[size_t(i)]);
    return 0;
}

double Project::longest(const QString& what, int i) const {
    if (i < 0) return 0;
    if (what == "section" && i < sectionCount()) {
        const Section& s = m_state.sections[size_t(i)];
        const double shown = endOf(s) - s.trimStart;
        return shown > 0 ? lengthOf(s) * (clipLength(s) - s.trimStart) / shown : 0;
    }
    if (what == "music" && i < int(m_state.music.size())) return musicReach(m_state.music[size_t(i)]).to - m_state.music[size_t(i)].from;
    return what == "title" ? 3600 : 0;
}

void Project::setLength(const QString& what, int i, double seconds, bool bySpeed) {
    const double was = lengthOfThing(what, i);
    if (was <= 0 || !(seconds > 0)) return;
    if (what == "title") return setTitle(i, {{"seconds", seconds}});
    if (what == "music") return setMusic(i, {{"seconds", seconds}});
    m_player->pause();
    editAll({}, [&](ProjectState& state) {
        Section& s = state.sections[size_t(i)];
        if (bySpeed && !isEmpty(s)) {
            const double times = was / seconds;
            s.speed = {std::clamp(s.speed.start * times, kSlowest, kFastest), std::clamp(s.speed.end * times, kSlowest, kFastest)};
            return;
        }
        // A speed that changes on the way does so over the whole of it, so its length goes evenly with that of the part shown.
        const double fps = m_library.facts(s.clip).fps, step = fps > 0 ? 1 / fps : 1.0 / 30;
        const double end = s.trimStart + std::max(step, (endOf(s) - s.trimStart) * seconds / was);
        s.trimEnd = end > clipLength(s) - 0.5 * step ? -1 : end;
    });
    clampToTrim();
}

// ---- Its colour on the timeline

void Project::setLabel(const QString& what, int i, const QString& label) {
    if (i < 0) return;
    editAll({}, [&](ProjectState& s) {
        if (what == "title" && i < int(s.titles.size())) s.titles[size_t(i)].label = label;
        if (what == "music" && i < int(s.music.size())) s.music[size_t(i)].label = label;
        if (what != "section" || i >= int(s.sections.size()) || isEmpty(s.sections[size_t(i)])) return;
        if (label.isEmpty()) s.sections[size_t(i)].settings.remove("label");
        else s.sections[size_t(i)].settings["label"] = label;
    });
}

// ---- Its file

QString Project::fileOf(const QString& what, int i) const {
    if (what == "section" && i >= 0 && i < sectionCount() && !isEmpty(m_state.sections[size_t(i)])) return m_state.sections[size_t(i)].clip;
    if (what == "music" && i >= 0 && i < int(m_state.music.size())) return m_state.music[size_t(i)].file;
    return {};
}

int Project::usesOf(const QString& file) const {
    return int(std::count_if(m_state.sections.begin(), m_state.sections.end(), [&](const Section& s) { return s.clip == file; }) +
               std::count_if(m_state.music.begin(), m_state.music.end(), [&](const Music& m) { return m.file == file; }));
}

bool Project::canRemoveFromBase(const QString& file) const {
    if (m_state.sounds.contains(file)) return true;
    // The window always shows something: the last clip stays.
    return mediaCount() > 1 && std::any_of(m_state.media.begin(), m_state.media.end(), [&](const Section& m) { return m.clip == file; });
}

void Project::removeFromBase(const QString& file) {
    if (!canRemoveFromBase(file)) return;
    for (const Track& t : m_state.tracks)
        if (t.locked && (std::any_of(m_state.sections.begin(), m_state.sections.end(), [&](const Section& s) { return s.onTrack == t.id && s.clip == file; }) ||
                         std::any_of(m_state.music.begin(), m_state.music.end(), [&](const Music& m) { return m.track == t.id && m.file == file; })))
            return void(emit refused(nameOf(t)));
    m_player->pause();
    const Section shown = here();
    const bool alone = previewing();
    const QString name = QString("remove %1").arg(SectionId::fresh().value);
    editAll(name, [&](ProjectState& s) {
        std::erase_if(s.music, [&](const Music& m) { return m.file == file; });
        s.sounds.removeAll(file);
    });
    bool moved = false;
    const bool done = editAll(name, [&](ProjectState& s) {
        const auto gone = [&](const Section& x) { return x.clip == file; };
        if (s.media.size() < 2 || std::none_of(s.media.begin(), s.media.end(), gone)) return;
        // To where the person was, or to what comes after it now.
        const auto before = [&](const std::vector<Section>& list) { return int(std::count_if(list.begin(), list.begin() + std::min(m_place.index, int(list.size())), std::not_fn(gone))); };
        int index = before(alone ? s.media : s.sections);
        std::erase_if(s.media, gone);
        std::erase_if(s.sections, gone);
        if (std::all_of(s.sections.begin(), s.sections.end(), isEmpty)) s.sections.clear();
        const bool media = alone ? shown.clip != file || s.sections.empty() : s.sections.empty();
        if (media != alone) index = 0;
        m_place = {media, std::clamp(index, 0, int((media ? s.media : s.sections).size()) - 1)};
        moved = shown.clip == file || media != alone;
    });
    if (done && moved) previewing() ? arrive(here().trimStart) : goToTimeline(startOf(m_place.index), false, true);
    if (done && moved) emit placeChanged();
}

}  // namespace e360
