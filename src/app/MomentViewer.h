// Plays one highlight on its own, exactly as it would come on the timeline, while the project stays as it is. It has a
// player of its own, which only exists while the window with the highlights is open.
#pragma once

#include "app/Player.h"
#include "export/ExportJob.h"
#include "highlights/Highlights.h"

#include <functional>
#include <memory>

namespace e360 {

class MomentViewer : public QObject {
    Q_OBJECT
    Q_PROPERTY(e360::SphereView* view READ view WRITE setView NOTIFY changed)
    Q_PROPERTY(int index READ index NOTIFY changed)  // which highlight, or -1
    Q_PROPERTY(bool playing READ playing NOTIFY changed)
    Q_PROPERTY(bool loading READ loading NOTIFY changed)
    Q_PROPERTY(QString problem READ problem NOTIFY changed)
    Q_PROPERTY(double now READ now NOTIFY moved)  // seconds from its start, as watched
    Q_PROPERTY(double length READ length NOTIFY changed)

public:
    // `player` is the one of the window, which has to be quiet meanwhile.
    MomentViewer(Player* player, Highlights* highlights, QObject* parent = nullptr);

    // Makes everything that is needed to draw a section.
    void setPart(std::function<ExportPart(const Section&, std::shared_ptr<const Stabilizer>)> make) { m_make = std::move(make); }

    SphereView* view() const { return m_view; }
    void setView(SphereView* view);
    int index() const { return m_index; }
    bool playing() const { return m_own && m_own->playing(); }
    bool loading() const { return m_own && m_own->loading(); }
    QString problem() const { return m_own ? m_own->error() : QString(); }
    double now() const;
    double length() const { return m_pace.watched(m_part.end) - m_part.start; }

    Q_INVOKABLE void watch(int index, bool play = true);  // from its start
    Q_INVOKABLE void toggle();                            // from the start again when it has ended
    Q_INVOKABLE void goTo(double seconds, bool scrubbing = false);
    Q_INVOKABLE void close();  // lets go of the clip

signals:
    void changed();
    void moved();

private:
    void dress();  // what stays the same for the whole highlight
    void turn();   // what goes with the time
    void follow();  // the highlights were chosen anew

    Player* m_player;
    Highlights* m_highlights;
    std::function<ExportPart(const Section&, std::shared_ptr<const Stabilizer>)> m_make;
    std::unique_ptr<Player> m_own;
    QPointer<SphereView> m_view;
    Section m_section;
    ExportPart m_part;
    Pace m_pace;
    int m_index = -1;
};

}  // namespace e360
