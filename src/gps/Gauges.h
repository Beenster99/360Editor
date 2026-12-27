// The gauges that lie over the picture, drawn on the processor. The preview and the export draw the same ones.
#pragma once

#include "gps/GpsLook.h"
#include "gps/GpsTrack.h"
#include "media/Pace.h"
#include "render/Overlay.h"

#include <QMutex>
#include <QSize>
#include <memory>
#include <vector>

namespace e360 {

// A stretch of the timeline that a ride belongs to.
struct RidePart {
    double from = 0, to = 0;  // on the timeline
    double clipFrom = 0;      // the clip's own time at `from`
    Pace pace;
    double start = 0;         // when the clip began, UTC
    std::shared_ptr<const GpsTrack> ride;
    double momentAt(double seconds) const { return start + pace.clip(seconds - from + clipFrom); }
    bool operator==(const RidePart&) const = default;
};

// Where a gauge lies in a picture of this shape, in parts of the picture. It never sticks out.
QRectF gaugeBox(GaugeKind kind, const GpsLook& look, double aspect);
QString speedWords(double metresASecond, bool miles);  // with its unit

// The gauges of a timeline. Each is drawn again only when what it shows has changed. Any thread may ask.
class GaugeSet {
public:
    GaugeSet(GpsLook look, std::vector<RidePart> parts) : m_look(std::move(look)), m_parts(std::move(parts)) {}
    std::vector<Overlay> at(double seconds, QSize picture) const;
    // One for another thread and another size, which would otherwise have to share what is drawn.
    std::shared_ptr<const GaugeSet> copy() const { return std::make_shared<GaugeSet>(m_look, m_parts); }
    bool shows(const GpsLook& look, const std::vector<RidePart>& parts) const { return look == m_look && parts == m_parts; }

private:
    struct Drawn {
        std::vector<double> key;  // what it shows
        const GpsTrack* ride = nullptr;
        Overlay overlay;
    };
    GpsLook m_look;
    std::vector<RidePart> m_parts;
    mutable QMutex m_mutex;
    mutable QSize m_size;
    mutable std::array<Drawn, kGaugeCount> m_drawn;
};

}  // namespace e360
