#include "track/TrackTest.h"

#include <QCoreApplication>
#include <QFile>
#include <QTextStream>
#include <algorithm>
#include <memory>

namespace e360 {

void runTrackTest(Player& player, Tracker& tracker, double pan, double tilt, const QString& report) {
    const auto begin = [&player, &tracker, pan, tilt, report, started = std::make_shared<bool>(false)] {
        if (!player.loading() && !player.error().isEmpty()) return QCoreApplication::exit(1);
        if (*started || !tracker.ready() || !player.view() || !player.view()->shown()) return;
        *started = true;
        player.view()->setPose({pan, tilt, 0, 90, 0});
        const SphereView& view = *player.view();
        tracker.track({view.directionAt(view.width() / 2, view.height() / 2).value()});
    };
    QObject::connect(&player, &Player::positionChanged, &tracker, begin, Qt::QueuedConnection);
    QObject::connect(&player, &Player::clipChanged, &tracker, begin, Qt::QueuedConnection);
    QObject::connect(&tracker, &Tracker::readyChanged, &tracker, begin, Qt::QueuedConnection);
    QObject::connect(&tracker, &Tracker::finished, &tracker, [&player, &tracker, report] {
        const Tracker::Result& r = tracker.result();
        QFile file(report);
        const bool wrote = file.open(QIODevice::WriteOnly | QIODevice::Text);
        QTextStream out(&file);
        out << player.title() << "\n" << player.summary() << "\n";
        if (!r.error.empty()) out << "Error: " << QString::fromStdString(r.error) << "\n";
        out << "Ran on: " << QString::fromStdString(r.device) << "\n";
        if (!r.cardProblem.empty()) out << "Graphics card not used: " << QString::fromStdString(r.cardProblem) << "\n";
        out << "Looks: " << r.looks << ", seen in " << r.points.size() << "\n";
        out << "Speed: " << (r.seconds > 0 ? r.looks / r.seconds : 0) << " looks a second\n";
        out << (r.lost ? "Lost at " : "Followed to ") << r.end << " s of " << player.duration() << "\n";
        out << "Time, direction (right, forward, up), degrees across:\n";
        const size_t every = std::max<size_t>(1, r.points.size() / 60);
        for (size_t i = 0; i < r.points.size(); i += every) {
            const auto& p = r.points[i];
            out << p.time << "  " << p.direction[0] << " " << p.direction[1] << " " << p.direction[2] << "  " << p.size << "\n";
        }
        out.flush();
        QCoreApplication::exit(wrote && !r.points.empty() ? 0 : 1);
    }, Qt::QueuedConnection);
}

}  // namespace e360
