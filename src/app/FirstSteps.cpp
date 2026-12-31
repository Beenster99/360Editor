#include "app/FirstSteps.h"

#include <QSettings>
#include <algorithm>
#include <array>

namespace e360 {
namespace {

const QString kDone = "firstSteps/done", kAway = "firstSteps/away";

struct Step {
    const char *id, *title, *words, *help;
    bool sphere;  // only for 360 footage
};
constexpr std::array kSteps{
    Step{"look", QT_TRANSLATE_NOOP("e360::FirstSteps", "Look around"), QT_TRANSLATE_NOOP("e360::FirstSteps", "Drag the picture to turn the view. The mouse wheel zooms."), "02-look-around", true},
    Step{"add", QT_TRANSLATE_NOOP("e360::FirstSteps", "Put it in your video"),
         QT_TRANSLATE_NOOP("e360::FirstSteps", "Drag the clip from the media base onto the timeline, or choose Add to timeline above the picture."), "12-timeline", false},
    Step{"trim", QT_TRANSLATE_NOOP("e360::FirstSteps", "Keep the best part"),
         QT_TRANSLATE_NOOP("e360::FirstSteps", "On the timeline, drag the left or right end of the clip to where your video should start or end."), "12-timeline", false},
    Step{"keys", QT_TRANSLATE_NOOP("e360::FirstSteps", "Make the view move"),
         QT_TRANSLATE_NOOP("e360::FirstSteps", "Choose Add keyframe. Move the playhead on, turn the view, and add another. The view travels from one to the next."), "07-keyframes", true},
    Step{"save", QT_TRANSLATE_NOOP("e360::FirstSteps", "Save your project"), QT_TRANSLATE_NOOP("e360::FirstSteps", "Choose Save at the top. Your clips are never changed, so you can go on whenever you like."), "08-projects", false},
    Step{"export", QT_TRANSLATE_NOOP("e360::FirstSteps", "Make the video"), QT_TRANSLATE_NOOP("e360::FirstSteps", "Choose Export at the top right, then Export again. The file plays anywhere."), "06-export", false},
};

}  // namespace

FirstSteps::FirstSteps(Player* player, Project* project, Exporter* exporter, QObject* parent) : QObject(parent), m_player(player), m_project(project) {
    connect(project, &Project::changed, this, &FirstSteps::look);
    connect(player, &Player::clipChanged, this, &FirstSteps::changed);
    connect(exporter, &Exporter::finished, this, [this](bool ok) { if (ok) did("export"); });
}

void FirstSteps::begin() {
    const QSettings s;
    for (const QString& id : s.value(kDone).toStringList()) m_done << id;
    m_on = !s.value(kAway).toBool();
    look();
    emit changed();
}

int FirstSteps::next() const {
    const auto at = std::find_if(kSteps.begin(), kSteps.end(), [&](const Step& s) { return !m_done.contains(s.id) && (!s.sphere || m_player->is360()); });
    return at == kSteps.end() ? -1 : int(at - kSteps.begin());
}

QVariantMap FirstSteps::step() const {
    const int i = next();
    if (i < 0) return {{"number", 0}, {"of", int(kSteps.size())}, {"title", tr("That's all you need")},
                       {"words", tr("Titles, music and effects work the same way: choose them, then change them on the right. The help explains everything.")}, {"help", "21-how-do-i"}};
    const Step& s = kSteps[size_t(i)];
    return {{"number", i + 1}, {"of", int(kSteps.size())}, {"title", tr(s.title)}, {"words", tr(s.words)}, {"help", s.help}};
}

void FirstSteps::look() {
    if (!m_on) return;
    const auto any = [&](const auto& test) {
        const ProjectState& s = m_project->state();
        return std::any_of(s.sections.begin(), s.sections.end(), test) || std::any_of(s.media.begin(), s.media.end(), test);
    };
    if (!m_project->state().sections.empty()) did("add");
    if (any([](const Section& s) { return !isEmpty(s) && (s.trimStart > 0 || s.trimEnd >= 0); })) did("trim");
    if (any([](const Section& s) { return s.track.keys.size() > 1; })) did("keys");
    if (m_project->hasFile() && !m_project->dirty()) did("save");
}

void FirstSteps::did(const QString& id) {
    if (!m_on || m_done.contains(id)) return;
    m_done << id;
    keep();
    emit changed();
}

void FirstSteps::skip() {
    if (const int i = next(); i >= 0) did(kSteps[size_t(i)].id);
}

void FirstSteps::close() {
    m_on = false;
    keep();
    emit changed();
}

void FirstSteps::again() {
    m_done.clear();
    m_on = true;
    keep();
    emit changed();
}

void FirstSteps::keep() const {
    QSettings s;
    s.setValue(kDone, QStringList(m_done.begin(), m_done.end()));
    s.setValue(kAway, !m_on);
}

}  // namespace e360
