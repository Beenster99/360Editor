// A whole new timeline at once, for an edit that was worked out elsewhere.
#include "project/Project.h"

namespace e360 {

bool Project::replaceTimeline(std::vector<Section> sections, const std::function<void(ProjectState&)>& rest) {
    if (m_player->loading() || m_state.media.empty()) return false;
    m_player->pause();
    const bool changed = editAll({}, [&](ProjectState& s) {
        s.sections = std::move(sections);
        for (Section& one : s.sections) one.id = SectionId::fresh();
        rest(s);
        m_place = {s.sections.empty(), 0};
    });
    if (!changed) return true;  // it was like this already
    m_title = m_music = -1;
    m_state.sections.empty() ? arrive(here().trimStart) : goToTimeline(0, false, true);
    stateChanged();
    return true;
}

}  // namespace e360
