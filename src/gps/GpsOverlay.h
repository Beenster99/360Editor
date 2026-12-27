// GPS as the window sees it: which rides there are, which part of them each clip shows, and the gauges over the picture.
// Files and looks are kept in ProjectState::gps. When a clip began by the GPS clock is its setting "gps.start", once the
// person has lined it up; until then it is worked out from the file.
#pragma once

#include "gps/ClipClock.h"
#include "gps/Gauges.h"

#include <QObject>
#include <QUrl>
#include <QVariant>
#include <map>

namespace e360 {

class Project;
struct Section;

class GpsOverlay : public QObject {
    Q_OBJECT
    // Its settings show in place of the clip's.
    Q_PROPERTY(bool open READ isOpen WRITE setOpen NOTIFY changed)
    // Each has: name, about (when and how long), problem.
    Q_PROPERTY(QVariantList files READ files NOTIFY changed)
    // Speed, route and elevation. Each has: on, size, x, y, box (where it lies, in parts of the picture), there (it can be shown at the playhead).
    Q_PROPERTY(QVariantList gauges READ gauges NOTIFY changed)
    Q_PROPERTY(bool miles READ miles NOTIFY changed)
    Q_PROPERTY(bool dial READ dial NOTIFY changed)
    Q_PROPERTY(bool nearby READ nearby NOTIFY changed)
    Q_PROPERTY(bool box READ box NOTIFY changed)
    Q_PROPERTY(QColor color READ color NOTIFY changed)
    // The section at the playhead.
    Q_PROPERTY(bool hidden READ hidden NOTIFY changed)      // the person wants no gauges here
    Q_PROPERTY(bool lined READ lined NOTIFY changed)        // the person lined it up
    Q_PROPERTY(bool fits READ fits NOTIFY changed)          // a ride covers it
    Q_PROPERTY(QString about READ about NOTIFY changed)     // how the clip and the ride belong together, or why they don't
    Q_PROPERTY(QString moment READ moment NOTIFY placed)    // what the ride says at the playhead
    Q_PROPERTY(bool others READ others NOTIFY changed)      // there are other clips that say when they were filmed

public:
    explicit GpsOverlay(Project* project, QObject* parent = nullptr);

    bool isOpen() const { return m_open; }
    void setOpen(bool open);
    QVariantList files() const;
    QVariantList gauges() const;
    bool miles() const;
    bool dial() const;
    bool nearby() const;
    bool box() const;
    QColor color() const;
    bool hidden() const;
    bool lined() const;
    bool fits() const;
    QString about() const;
    QString moment() const;
    bool others() const;

    Q_INVOKABLE void add(const QList<QUrl>& files);
    Q_INVOKABLE void remove(int file);
    Q_INVOKABLE void set(const QVariantMap& values);             // miles, dial, nearby, box, color
    Q_INVOKABLE void setGauge(int gauge, const QVariantMap& values);  // on, size, x, y
    Q_INVOKABLE void setHidden(bool hidden);

    // Lining up the clip at the playhead, in all sections of it.
    Q_INVOKABLE void shift(double seconds);    // to a later part of the ride
    Q_INVOKABLE void setOffHere(int which = 0);  // the rider sets off at the playhead: the nearest time, or the one before or after
    Q_INVOKABLE void automatic();
    Q_INVOKABLE void useForOthers();  // the same difference between the clocks for every other clip

    // Everything there is to show. Never null; keeps what it has drawn until something changes.
    std::shared_ptr<const GaugeSet> set() const { return m_set; }

signals:
    void changed();
    void placed();

private:
    struct Read {
        std::shared_ptr<const GpsTrack> ride;
        QString error;
    };
    struct Fit {
        std::shared_ptr<const GpsTrack> ride;  // null when none covers the clip
        std::optional<ClipStart> start;
        bool lined = false;
    };
    void update();
    Fit fitOf(const Section& section) const;
    std::vector<std::shared_ptr<const GpsTrack>> rides() const;
    double playhead() const;  // clip time
    void begin(double utc);   // the clip at the playhead began then
    void startAt(const std::map<QString, double>& starts, const QString& name);

    Project* m_project;
    std::map<QString, Read> m_read;  // by file
    std::shared_ptr<const GaugeSet> m_set;
    bool m_open = false;
};

}  // namespace e360
