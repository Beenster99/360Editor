// Captions, and cutting out what was said. The words themselves are the business of src/words.
#include "project/Project.h"

#include <algorithm>
#include <cmath>

namespace e360 {

constexpr double kShortestPiece = 0.1;  // seconds; what is left over at a cut and shorter than this goes too

QVariantMap Project::captions() const {
    const CaptionStyle& c = m_state.captions;
    return {{"show", c.show}, {"amount", c.amount}, {"size", c.size}, {"rise", c.rise}, {"font", c.font}, {"bold", c.bold}, {"color", c.color}, {"back", int(c.back)}};
}

void Project::setCaptions(const QVariantMap& v) {
    editAll("captions " + QStringList(v.keys()).join(' '), [&](ProjectState& s) {
        CaptionStyle& c = s.captions;
        c.show = v.value("show", c.show).toBool();
        c.amount = std::clamp(v.value("amount", c.amount).toInt(), 0, 2);
        c.size = std::clamp(v.value("size", c.size).toDouble(), 2.0, 15.0);
        c.rise = std::clamp(v.value("rise", c.rise).toDouble(), 0.0, 90.0);
        c.font = v.value("font", c.font).toString();
        c.bold = v.value("bold", c.bold).toBool();
        if (const auto color = v.value("color", c.color).value<QColor>(); color.isValid()) c.color = color;
        c.back = TitleBack(std::clamp(v.value("back", int(c.back)).toInt(), 0, kTitleBackCount - 1));
    });
}

bool Project::cutOut(double from, double to) {
    if (previewing() || m_state.sections.empty() || !ready() || to - from < 1e-6) return false;
    struct Gone { double from, to; };  // on the timeline
    std::vector<Section> kept;
    std::vector<Gone> gone;
    int next = -1;  // the piece right after the cut
    double start = 0;
    for (const Section& s : m_state.sections) {
        const double length = lengthOf(s);
        const bool main = s.onTrack == kMainTrack;
        if (!main) start = s.at;
        double a = std::clamp(from - start, 0.0, length), b = std::clamp(to - start, 0.0, length);
        if (b - a < 1e-6) {
            if (main && start >= to - 1e-6 && next < 0) next = int(kept.size());
            kept.push_back(s);
            if (!main && start >= to - 1e-6) kept.back().at -= to - from;
            start += length;
            continue;
        }
        if (a < kShortestPiece) a = 0;
        if (length - b < kShortestPiece) b = length;
        const Pace pace = paceOf(s);
        const double first = pace.clip(s.trimStart + a), second = pace.clip(s.trimStart + b);
        // Both pieces keep every keyframe, as after a split, so the camera moves just as before.
        if (a > 0) {
            Section piece = s;
            piece.trimEnd = first;
            piece.speed.end = pace.speedAt(first);
            kept.push_back(std::move(piece));
        }
        if (b < length) {
            Section piece = s;
            piece.trimStart = second;
            piece.speed.start = pace.speedAt(second);
            if (!main) piece.at = std::min(start + a, from);
            if (a > 0) {
                piece.id = SectionId::fresh();
                piece.entrance = Blend::None;
            }
            if (main && next < 0) next = int(kept.size());
            kept.push_back(std::move(piece));
        }
        if (main) gone.push_back({start + a, start + b});
        start += length;
    }
    if (gone.empty() || std::all_of(kept.begin(), kept.end(), isEmpty)) return false;
    m_player->pause();
    const auto goneIn = [&](double a, double b) {
        double sum = 0;
        for (const Gone& g : gone) sum += std::max(0.0, std::min(b, g.to) - std::max(a, g.from));
        return sum;
    };
    const auto count = m_state.titles.size();
    // The sound that was split from clips loses the same moments, and closes up as they do.
    std::vector<Music> music;
    for (const Music& m : m_state.music) {
        if (!m.link) {
            music.push_back(m);
            continue;
        }
        double at = m.start;
        bool cut = false;
        const double end = m.start + m.seconds;
        const auto keep = [&](double until, bool more) {
            if (until - at < 0.02) return;
            Music piece = m;
            piece.start = at - goneIn(0, at);
            piece.from = m.from + at - m.start;
            piece.seconds = until - at;
            if (cut) piece.fadeIn = 0;
            if (more) piece.fadeOut = 0;
            music.push_back(piece);
        };
        for (const Gone& g : gone) {
            if (g.to <= at || g.from >= end) continue;
            keep(g.from, true);
            at = g.to;
            cut = true;
        }
        keep(end, false);
    }
    if (music.size() != m_state.music.size()) selectMusic(-1);
    editAll({}, [&](ProjectState& s) {
        s.sections = std::move(kept);
        s.music = std::move(music);
        std::erase_if(s.titles, [&](const Title& t) { return goneIn(t.start, t.end()) > t.seconds - 0.05; });
        for (Title& t : s.titles) {
            const double inside = goneIn(t.start, t.end());
            t.start -= goneIn(0, t.start);
            t.seconds = std::max(std::min(t.seconds, 0.2), t.seconds - inside);
        }
        for (Chapter& c : s.chapters) c.start -= goneIn(0, c.start);
        // Where nothing is left of a chapter, the next one begins there.
        for (size_t i = s.chapters.size(); i-- > 1;)
            if (s.chapters[i].start - s.chapters[i - 1].start < 0.05) s.chapters.erase(s.chapters.begin() + ptrdiff_t(i) - 1);
        if (!s.chapters.empty() && s.chapters.front().start < 0.05) s.chapters.front().start = 0;
        m_place = {false, next < 0 ? std::max(0, e360::mainCount(s.sections) - 1) : next};
    });
    if (m_state.titles.size() != count) selectTitle(-1);
    goToTimeline(std::min(from, timelineLength()), false, true);
    stateChanged();
    return true;
}

}  // namespace e360
