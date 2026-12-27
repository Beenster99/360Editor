// Lets the person say where the camera's or their own shadow is, so that it can be taken out of the picture.
#pragma once

#include "app/Player.h"
#include "project/Project.h"
#include "render/Shadow.h"

namespace e360 {

// What a section's settings say. They are kept as angles of the box in the world.
std::vector<ShadowMark> shadowMarksOf(const QVariantMap& settings);
double shadowStrengthOf(const QVariantMap& settings);

class ShadowMarker : public QObject {
    Q_OBJECT
    // Waiting for the person to drag a box round the shadow.
    Q_PROPERTY(bool picking READ picking WRITE setPicking NOTIFY changed)
    Q_PROPERTY(bool ready READ ready NOTIFY changed)
    Q_PROPERTY(int marks READ marks NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)

public:
    ShadowMarker(Player* player, Project* project, QObject* parent = nullptr);
    bool picking() const { return m_picking; }
    void setPicking(bool on);
    bool ready() const;
    int marks() const;
    QString message() const { return m_message; }
    // The corners of the box, in pixels of the preview.
    Q_INVOKABLE void pick(double x0, double y0, double x1, double y1);
    Q_INVOKABLE void clear();

signals:
    void changed();

private:
    void show();  // to the preview, for its picture
    Player* m_player;
    Project* m_project;
    bool m_picking = false;
    QString m_message;
};

}  // namespace e360
