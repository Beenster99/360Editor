#include "gps/GpsOverlay.h"

#include "project/Project.h"

#include <QDateTime>
#include <QFileInfo>
#include <QLocale>
#include <QTimeZone>
#include <algorithm>
#include <cmath>

namespace e360 {
namespace {

constexpr const char* kStart = "gps.start";
constexpr const char* kHide = "gps.hide";

QDateTime utc(double seconds) { return QDateTime::fromMSecsSinceEpoch(qint64(std::llround(seconds * 1000)), QTimeZone::UTC); }

// This computer's zone when its own clocks showed `local`, in hours.
double zoneHere(double local) {
    const QDateTime t = utc(local);
    return QDateTime(t.date(), t.time()).offsetFromUtc() / 3600.0;
}

QString lasting(double seconds) {
    const auto s = qlonglong(std::llround(std::max(0.0, seconds)));
    return QStringLiteral("%1:%2:%3").arg(s / 3600).arg(s / 60 % 60, 2, 10, QChar('0')).arg(s % 60, 2, 10, QChar('0'));
}

QString date(double seconds) { return QLocale().toString(utc(seconds), QStringLiteral("d MMM yyyy, HH:mm")); }

}  // namespace

GpsOverlay::GpsOverlay(Project* project, QObject* parent) : QObject(parent), m_project(project), m_set(std::make_shared<GaugeSet>(GpsLook(), std::vector<RidePart>())) {
    connect(project, &Project::changed, this, &GpsOverlay::update);
    connect(project, &Project::placeChanged, this, &GpsOverlay::placed);
}

void GpsOverlay::update() {
    const ProjectState& s = m_project->state();
    std::erase_if(m_read, [&](const auto& r) { return std::find(s.gps.files.begin(), s.gps.files.end(), r.first) == s.gps.files.end(); });
    for (const QString& file : s.gps.files)
        if (const auto [it, isNew] = m_read.try_emplace(file); isNew) it->second.ride = GpsTrack::read(file, it->second.error);
    if (m_project->title() >= 0 || m_project->music() >= 0 || s.sections.empty()) m_open = false;

    std::vector<RidePart> parts;
    for (int i = 0; !s.gps.files.empty() && i < int(s.sections.size()); ++i) {
        const Section& one = s.sections[size_t(i)];
        if (isEmpty(one) || one.settings.value(kHide).toBool()) continue;
        const Fit fit = fitOf(one);
        if (!fit.ride) continue;
        const double end = m_project->endOfSection(i);
        parts.push_back({m_project->onTimelineOf(i, one.trimStart), m_project->onTimelineOf(i, end), one.trimStart,
                         one.speed.plain() ? Pace() : Pace(one.trimStart, end, one.speed), fit.start->utc, fit.ride});
    }
    if (!m_set->shows(s.gps.look, parts)) m_set = std::make_shared<GaugeSet>(s.gps.look, std::move(parts));
    emit changed();
    emit placed();
}

std::vector<std::shared_ptr<const GpsTrack>> GpsOverlay::rides() const {
    std::vector<std::shared_ptr<const GpsTrack>> out;
    for (const QString& file : m_project->state().gps.files)
        if (const auto it = m_read.find(file); it != m_read.end() && it->second.ride) out.push_back(it->second.ride);
    return out;
}

GpsOverlay::Fit GpsOverlay::fitOf(const Section& s) const {
    Fit fit;
    const ClipFacts& facts = m_project->facts(s.clip);
    if (!facts.usable()) return fit;
    const auto all = rides();
    if (const QVariant start = s.settings.value(kStart); start.isValid() && start.toDouble() > 0) {
        fit.start = ClipStart{start.toDouble(), {}};
        fit.lined = true;
    } else {
        const ClipClock clock = readClock(QFileInfo(s.clip).fileName(), facts.stamp, facts.duration);
        fit.start = startOf(clock, facts.duration, all, zoneHere(clock.raw().value_or(0)));
    }
    if (!fit.start) return fit;
    double most = 0;
    for (const auto& ride : all)
        if (const double shared = std::min(ride->end(), fit.start->utc + facts.duration) - std::max(ride->start(), fit.start->utc); shared > most) {
            most = shared;
            fit.ride = ride;
        }
    return fit;
}

double GpsOverlay::playhead() const { return m_project->inClip(m_project->now()); }

void GpsOverlay::setOpen(bool open) {
    if (open == m_open) return;
    if (open) {
        m_project->selectTitle(-1);
        m_project->selectMusic(-1);
    }
    m_open = open;
    emit changed();
}

QVariantList GpsOverlay::files() const {
    QVariantList out;
    for (const QString& file : m_project->state().gps.files) {
        const auto it = m_read.find(file);
        QString about, problem;
        if (it != m_read.end() && it->second.ride) {
            const GpsTrack& r = *it->second.ride;
            const double length = r.length() / (miles() ? 1609.344 : 1000);
            about = tr("%1 UTC · %2 · %3 %4").arg(date(r.start()), lasting(r.end() - r.start()), QString::number(length, 'f', length < 10 ? 1 : 0), miles() ? tr("miles") : tr("km"));
        } else if (it != m_read.end()) problem = it->second.error;
        out << QVariantMap{{"name", QFileInfo(file).fileName()}, {"about", about}, {"problem", problem}};
    }
    return out;
}

QVariantList GpsOverlay::gauges() const {
    QVariantList out;
    const GpsLook& look = m_project->state().gps.look;
    const Fit fit = m_project->sectionIndex() < 0 ? Fit() : fitOf(m_project->here());
    for (int k = 0; k < kGaugeCount; ++k) {
        const Gauge& g = look.gauges[size_t(k)];
        const bool there = fit.ride && !hidden() && (GaugeKind(k) != GaugeKind::Elevation || fit.ride->hasElevation());
        out << QVariantMap{{"on", g.on}, {"size", g.size}, {"x", g.x}, {"y", g.y}, {"box", gaugeBox(GaugeKind(k), look, m_project->aspect())}, {"there", there}};
    }
    return out;
}

bool GpsOverlay::miles() const { return m_project->state().gps.look.miles; }
bool GpsOverlay::dial() const { return m_project->state().gps.look.dial; }
bool GpsOverlay::nearby() const { return m_project->state().gps.look.nearby; }
bool GpsOverlay::box() const { return m_project->state().gps.look.box; }
QColor GpsOverlay::color() const { return m_project->state().gps.look.color; }
bool GpsOverlay::hidden() const { return m_project->here().settings.value(kHide).toBool(); }
bool GpsOverlay::lined() const { return m_project->here().settings.contains(kStart); }
bool GpsOverlay::fits() const { return fitOf(m_project->here()).ride != nullptr; }

QString GpsOverlay::about() const {
    if (rides().empty()) return {};
    const Fit fit = fitOf(m_project->here());
    if (!fit.start) return tr("This clip doesn't say when it was filmed. Go to where you set off and use the button below.");
    if (!fit.ride) return tr("No ride covers this clip, which seems to begin on %1 UTC. Add the ride of that day, or line it up yourself.").arg(date(fit.start->utc));
    if (fit.lined) return tr("Lined up by you.");
    if (!fit.start->zone) return tr("Lined up by the clip's clock.");
    const double z = *fit.start->zone;
    const int minutes = int(std::lround(std::abs(z) * 60));
    const QString zone = QStringLiteral("UTC%1%2%3").arg(z < 0 ? QStringLiteral("−") : QStringLiteral("+")).arg(minutes / 60).arg(minutes % 60 ? QStringLiteral(":%1").arg(minutes % 60, 2, 10, QChar('0')) : QString());
    return tr("Lined up by the clip's clock. The clip doesn't say its time zone, so %1 is a guess. If the ride is hours out, use the hour buttons.").arg(zone);
}

QString GpsOverlay::moment() const {
    const Fit fit = fitOf(m_project->here());
    if (!fit.ride) return {};
    const double when = fit.start->utc + playhead();
    if (when < fit.ride->start()) return tr("The ride has not begun here");
    if (when > fit.ride->end()) return tr("The ride is over here");
    const auto m = fit.ride->at(when);
    return tr("%1 into the ride · %2").arg(lasting(when - fit.ride->start()), m ? speedWords(m->speed, miles()) : tr("recording stopped"));
}

bool GpsOverlay::others() const {
    const auto& media = m_project->state().media;
    return std::any_of(media.begin(), media.end(), [&](const Section& m) {
        const ClipFacts& f = m_project->facts(m.clip);
        return m.clip != m_project->here().clip && readClock(QFileInfo(m.clip).fileName(), f.stamp, f.duration).raw();
    });
}

void GpsOverlay::add(const QList<QUrl>& files) {
    if (m_project->state().media.empty()) return void(emit m_project->failed(tr("Open your clips first, then add the ride.")));
    m_project->editGps({}, [&](Gps& g) {
        // The first time, in the units people use here. British roads have miles.
        if (g.files.empty() && g.look == GpsLook()) g.look.miles = QLocale::system().measurementSystem() != QLocale::MetricSystem;
        for (const QUrl& url : files)
            if (const QString f = url.toLocalFile(); !f.isEmpty() && std::find(g.files.begin(), g.files.end(), f) == g.files.end()) g.files.push_back(f);
    });
    if (!m_project->state().sections.empty()) setOpen(true);
}

void GpsOverlay::remove(int i) {
    if (i < 0 || i >= int(m_project->state().gps.files.size())) return;
    m_project->editGps({}, [&](Gps& g) { g.files.erase(g.files.begin() + i); });
}

void GpsOverlay::set(const QVariantMap& v) {
    m_project->editGps("gps " + v.keys().join(' '), [&](Gps& g) {
        g.look.miles = v.value("miles", g.look.miles).toBool();
        g.look.dial = v.value("dial", g.look.dial).toBool();
        g.look.nearby = v.value("nearby", g.look.nearby).toBool();
        g.look.box = v.value("box", g.look.box).toBool();
        if (const auto c = v.value("color", g.look.color).value<QColor>(); c.isValid()) g.look.color = c;
    });
}

void GpsOverlay::setGauge(int i, const QVariantMap& v) {
    if (i < 0 || i >= kGaugeCount) return;
    m_project->editGps(QString("gauge %1 %2").arg(i).arg(v.keys().join(' ')), [&](Gps& g) {
        Gauge& a = g.look.gauges[size_t(i)];
        a.on = v.value("on", a.on).toBool();
        a.size = std::clamp(v.value("size", a.size).toDouble(), kSmallestGauge, kLargestGauge);
        a.x = std::clamp(v.value("x", a.x).toDouble(), 0.0, 1.0);
        a.y = std::clamp(v.value("y", a.y).toDouble(), 0.0, 1.0);
        if (v.contains("x") || v.contains("y")) {
            // Where it really is, so that dragging back from an edge is felt at once.
            const QRectF b = gaugeBox(GaugeKind(i), g.look, m_project->aspect());
            a.x = b.center().x();
            a.y = b.center().y();
        }
    });
}

void GpsOverlay::setHidden(bool hidden) {
    if (hidden) m_project->setSetting(kHide, true);
    else m_project->clearSettings(kHide);
}

void GpsOverlay::startAt(const std::map<QString, double>& starts, const QString& name) {
    m_project->editSettings(name, [&](const Section& s, QVariantMap& settings) {
        if (const auto it = starts.find(s.clip); it != starts.end()) settings[kStart] = it->second;
    });
}

void GpsOverlay::begin(double utc) { startAt({{m_project->here().clip, std::round(utc * 1000) / 1000}}, {}); }

void GpsOverlay::shift(double seconds) {
    const auto all = rides();
    if (all.empty()) return;
    const Fit fit = fitOf(m_project->here());
    begin(fit.start ? fit.start->utc + seconds : all.front()->start());
}

void GpsOverlay::setOffHere(int which) {
    const auto all = rides();
    if (all.empty()) return;
    const Fit fit = fitOf(m_project->here());
    const double here = playhead();
    std::vector<double> times;
    for (const auto& ride : all) {
        times.insert(times.end(), ride->departures().begin(), ride->departures().end());
        // Many recordings begin on the move.
        if (ride->departures().empty()) times.push_back(ride->start());
    }
    std::sort(times.begin(), times.end());
    if (!fit.start) return begin(times.front() - here);
    const double now = fit.start->utc + here;
    auto best = times.end();
    for (auto it = times.begin(); it != times.end(); ++it) {
        if ((which < 0 && *it > now - 0.5) || (which > 0 && *it < now + 0.5)) continue;
        if (best == times.end() || std::abs(*it - now) < std::abs(*best - now)) best = it;
    }
    if (best != times.end()) begin(*best - here);
}

void GpsOverlay::automatic() {
    const QString clip = m_project->here().clip;
    m_project->editSettings({}, [&](const Section& s, QVariantMap& settings) {
        if (s.clip == clip) settings.remove(kStart);
    });
}

void GpsOverlay::useForOthers() {
    const auto clockOf = [&](const QString& clip) {
        const ClipFacts& f = m_project->facts(clip);
        return readClock(QFileInfo(clip).fileName(), f.stamp, f.duration).raw();
    };
    const QString here = m_project->here().clip;
    const Fit fit = fitOf(m_project->here());
    const auto mine = clockOf(here);
    if (!fit.start || !mine) return;
    std::map<QString, double> starts;
    for (const Section& m : m_project->state().media)
        if (const auto theirs = clockOf(m.clip)) starts[m.clip] = *theirs + fit.start->utc - *mine;
    startAt(starts, {});
}

}  // namespace e360
