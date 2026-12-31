#include "app/MomentViewer.h"

#include <algorithm>

namespace e360 {

MomentViewer::MomentViewer(Player* player, Highlights* highlights, QObject* parent) : QObject(parent), m_player(player), m_highlights(highlights) {
    connect(highlights, &Highlights::changed, this, &MomentViewer::follow);
    connect(player, &Player::volumeChanged, this, [this] { if (m_own) m_own->setVolume(m_player->volume()); });
}

void MomentViewer::setView(SphereView* view) {
    if (m_view == view) return;
    m_view = view;
    if (m_own) m_own->setView(view);
    emit changed();
}

double MomentViewer::now() const { return m_own && m_index >= 0 ? std::clamp(m_pace.watched(m_own->position()) - m_part.start, 0.0, length()) : 0; }

void MomentViewer::watch(int index, bool play) {
    const auto section = m_highlights->sectionOf(index);
    if (!section) return;
    m_player->pause();
    if (!m_own) {
        m_own = std::make_unique<Player>();
        m_own->setView(m_view);
        m_own->setLightCopies(m_player->lightCopies());
        m_own->setVolume(m_player->volume());
        connect(m_own.get(), &Player::clipShown, this, &MomentViewer::dress);
        connect(m_own.get(), &Player::presented, this, &MomentViewer::turn);
        connect(m_own.get(), &Player::positionChanged, this, &MomentViewer::moved);
        for (auto signal : {&Player::playingChanged, &Player::clipChanged}) connect(m_own.get(), signal, this, &MomentViewer::changed);
    }
    m_index = index;
    m_section = *section;
    const auto motion = m_highlights->motionOf(m_section.clip);
    m_part = m_make(m_section, motion);
    m_pace = Pace(m_part.start, m_part.end, m_part.speed);
    m_own->pause();
    m_own->giveMotion(m_part.clip, motion);
    m_own->setStabilizeSettings(m_part.stabilize);
    const Player::Part course{m_section.clip, m_section.lensSwapped, m_part.start, m_part.end, {}, {}, -1, m_part.volume, m_part.speed, m_part.clean};
    m_own->setCourse(course, {}, {});
    m_own->show(m_section.clip, m_section.lensSwapped, m_part.start);
    m_own->setCourse(course, {}, {});  // another clip has none yet
    if (m_view && m_view->shown() && m_view->shown()->clip == m_own->clip()) dress();
    if (play) m_own->play();
    emit changed();
    emit moved();
}

void MomentViewer::toggle() {
    if (!m_own || m_index < 0) return;
    if (!m_own->playing() && m_own->position() > m_part.end - 1.5 / std::max(1.0, m_own->fps())) m_own->seek(m_part.start);
    m_own->toggle();
}

void MomentViewer::goTo(double seconds, bool scrubbing) {
    if (!m_own || m_index < 0) return;
    // The end itself is the first moment left out.
    const double last = std::max(0.0, length() - 1 / std::max(1.0, m_own->fps()));
    m_own->seek(m_pace.clip(m_part.start + std::clamp(seconds, 0.0, last)), scrubbing);
}

void MomentViewer::close() {
    m_index = -1;
    m_own.reset();
    if (m_view) m_view->show(nullptr);
    emit changed();
    emit moved();
}

void MomentViewer::dress() {
    if (!m_view) return;
    m_view->setJoin(m_part.join);
    m_view->setLook(m_part.look);
    m_view->setEffects(m_part.effects);
    m_view->setFraming(m_part.framing);
}

void MomentViewer::turn() {
    if (!m_view || m_index < 0) return;
    m_view->setPose(m_part.camera(m_own->position()));
    m_view->setShadow(shadowAt(m_part.shadows, m_part.shadowStrength, m_part.stabilizer.get(), m_own->position()));
}

void MomentViewer::follow() {
    if (m_index < 0 || m_highlights->sectionOf(m_index) == m_section) return;
    for (int i = 0; i < m_highlights->count(); ++i)
        if (m_highlights->sectionOf(i) == m_section) {
            m_index = i;
            return emit changed();
        }
    // It is no longer among them.
    m_index = -1;
    m_own->pause();
    if (m_view) m_view->show(nullptr);
    emit changed();
    emit moved();
}

}  // namespace e360
