// Words over the picture: what the person set, and the pictures made from it. The preview and the export draw the
// same pictures, so they match.
#pragma once

#include "render/Overlay.h"

#include <QColor>
#include <QMutex>
#include <QSize>
#include <QString>
#include <QVariantMap>
#include <vector>

namespace e360 {

enum class TitleBack { None, Shadow, Box, Outline };
constexpr int kTitleBackCount = 4;

struct Title {
    double start = 0, seconds = 4;  // on the timeline
    double fade = 0.5;              // seconds to come and to go, inside the time above
    QString text;
    QString font;                   // a family, or empty for the program's own
    double size = 8;                // hundredths of the picture's shorter side
    bool bold = true, italic = false;
    QColor color = Qt::white;
    int align = 0;                  // of its lines: -1 left, 0 centre, 1 right
    TitleBack back = TitleBack::Shadow;
    // Where it is in the picture, 0 to 1 from the top left: its left edge, middle or right edge, as its lines go, and
    // half way down.
    double x = 0.5, y = 0.5;
    QString label = {};             // the colour of its block on the timeline, or empty
    int track = 2;  // of the timeline, see project/Tracks.h
    // When it can't be seen, because of what lies on higher tracks: from and to, in seconds of the timeline. Worked out, never saved.
    std::vector<std::pair<double, double>> covered = {};
    double end() const { return start + seconds; }
    bool operator==(const Title&) const = default;
};

// Where the title lies in a picture of this shape, in parts of the picture. Lines wrap before they reach the edges.
QRectF titleBox(const Title& title, double aspect);
// Everything but its time, by the names above, and `box`. For the window.
QVariantMap titleLooks(const Title& title, double aspect);
// Changes the ones that are named.
void setTitleLooks(Title& title, const QVariantMap& values, double aspect);
// How strongly it shows at a moment of the timeline, 0 to 1.
double titleStrength(const Title& title, double seconds);
// Its words, just as large as they need to be, and where they go.
Overlay drawTitle(const Title& title, QSize picture);

// Every title of a timeline. Draws each when it is first needed and keeps it. Any thread may ask.
class TitleSet {
public:
    explicit TitleSet(std::vector<Title> titles = {}) : m_titles(std::move(titles)) {}
    const std::vector<Title>& titles() const { return m_titles; }
    // `solid` is a title that shows in full for all of its time, without its fades: the one being edited.
    std::vector<Overlay> at(double seconds, QSize picture, int solid = -1) const;

private:
    std::vector<Title> m_titles;
    mutable QMutex m_mutex;
    mutable QSize m_size;
    mutable std::vector<Overlay> m_drawn;
};

}  // namespace e360
