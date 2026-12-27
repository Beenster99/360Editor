// The chapters of the timeline: adding, naming and moving them. They stay with their pictures as titles do.
#include "project/Project.h"

#include <algorithm>
#include <cmath>

namespace e360 {

constexpr double kBetweenChapters = 0.5;  // seconds, so that each can still be got hold of

QVariantList Project::makeChapters() const {
    QVariantList out;
    const auto& all = m_state.chapters;
    for (size_t i = 0; i < all.size(); ++i) {
        const double end = i + 1 < all.size() ? all[i + 1].start : std::max(all[i].start, timelineLength());
        out << QVariantMap{{"start", all[i].start}, {"seconds", end - all[i].start}, {"name", all[i].name}};
    }
    return out;
}

int Project::addChapter() {
    if (previewing() || m_state.sections.empty()) return -1;
    m_player->pause();
    const double at = std::min(now(), std::max(0.0, timelineLength() - kBetweenChapters));
    const auto near = [&](const Chapter& c) { return std::abs(c.start - at) < kBetweenChapters; };
    if (std::none_of(m_state.chapters.begin(), m_state.chapters.end(), near)) {
        editAll({}, [&](ProjectState& s) {
            // The first one has to be at the very start, or websites ignore them all.
            if (s.chapters.empty() && at >= kBetweenChapters) s.chapters.push_back({0, tr("Start")});
            const auto next = std::find_if(s.chapters.begin(), s.chapters.end(), [&](const Chapter& c) { return c.start > at; });
            s.chapters.insert(next, {at < kBetweenChapters ? 0 : at, {}});
        });
    }
    return int(std::find_if(m_state.chapters.begin(), m_state.chapters.end(), near) - m_state.chapters.begin());
}

void Project::removeChapter(int i) {
    if (i < 0 || i >= int(m_state.chapters.size())) return;
    editAll({}, [&](ProjectState& s) { s.chapters.erase(s.chapters.begin() + i); });
}

void Project::clearChapters() {
    editAll({}, [](ProjectState& s) { s.chapters.clear(); });
}

void Project::setChapter(int i, const QVariantMap& v) {
    if (i < 0 || i >= int(m_state.chapters.size())) return;
    editAll(QString("chapter %1 %2").arg(i).arg(v.keys().join(' ')), [&](ProjectState& s) {
        Chapter& c = s.chapters[size_t(i)];
        if (v.contains("name")) c.name = v["name"].toString().simplified();
        if (v.contains("start")) {
            const double low = i ? s.chapters[size_t(i) - 1].start + kBetweenChapters : 0;
            const double high = (i + 1 < int(s.chapters.size()) ? s.chapters[size_t(i) + 1].start : timelineLength()) - kBetweenChapters;
            c.start = std::clamp(v["start"].toDouble(), low, std::max(low, high));
        }
    });
}

void Project::setPublish(const Publish& details, std::vector<Chapter> chapters) {
    for (Chapter& c : chapters) c.start = std::clamp(c.start, 0.0, timelineLength());
    std::stable_sort(chapters.begin(), chapters.end(), [](const Chapter& a, const Chapter& b) { return a.start < b.start; });
    editAll({}, [&](ProjectState& s) {
        s.publish = details;
        s.chapters = std::move(chapters);
    });
}

}  // namespace e360
