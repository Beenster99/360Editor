#include "app/SpeedTest.h"

#include "app/Player.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QTimer>
#include <algorithm>
#include <memory>

namespace e360 {
namespace {

QString decodeSpeed(const QString& clip, bool keepOnCard) {
    ReaderOptions options;
    options.keepOnCard = keepOnCard;
    std::string error;
    auto reader = ClipReader::open(std::filesystem::path(clip.toStdU16String()), options, error);
    if (!reader) return QString::fromStdString(error);
    if (!reader->next()) return "no pictures";
    QElapsedTimer t;
    t.start();
    int n = 0;
    bool onCard = false;
    while (t.elapsed() < 4000) {
        const auto f = reader->next();
        if (!f) break;
        onCard = f->picture[0]->gpu() != nullptr;
        ++n;
    }
    double at;
    reader->takeAudio(at);
    const double took = std::max(1e-3, double(t.nsecsElapsed()) / 1e9);
    const QString why = keepOnCard && !onCard ? " because " + QString::fromStdString(reader->cardProblem()) : QString();
    return QString("%1 frames a second (clip needs %2), pictures %3%4")
        .arg(n / took, 0, 'f', 1).arg(reader->info().fps, 0, 'f', 2).arg(onCard ? "on the graphics card" : "in memory", why);
}

}  // namespace

void runSpeedTest(Player& player, const QString& clip, const QString& reportPath, double seconds) {
    QString report = "360Editor " + QCoreApplication::applicationVersion() + " speed test\n";
    if (!clip.isEmpty()) {
        report += "Decode only, new way: " + decodeSpeed(clip, true) + "\n";
        report += "Decode only, old way: " + decodeSpeed(clip, false) + "\n";
    }

    // The longest a picture stayed on screen shows a hitch that the counts can hide, such as one between two clips.
    struct Pictures {
        QElapsedTimer since;
        qint64 longest = 0;
        double longestAt = 0;
        int crossings = 0;
    };
    const auto pictures = std::make_shared<Pictures>();
    QObject::connect(&player, &Player::presented, &player, [&player, pictures] {
        if (!player.playing()) return;
        if (pictures->since.isValid() && pictures->since.elapsed() > pictures->longest) {
            pictures->longest = pictures->since.elapsed();
            pictures->longestAt = player.position();
        }
        pictures->since.start();
    });
    QObject::connect(&player, &Player::crossed, &player, [pictures] { ++pictures->crossings; });

    const auto finish = [&player, reportPath, pictures](QString text) {
        const auto& h = player.health();
        text += player.summary() + "\n" + player.details().join("\n") + "\n";
        text += QString("Played to %1 s: %2 frames shown, %3 skipped, %4 stalls\n")
                    .arg(player.position(), 0, 'f', 2).arg(h.shown).arg(h.skipped).arg(h.stalls);
        text += QString("Longest time on one picture: %1 ms, at %2 s of its clip\n").arg(pictures->longest).arg(pictures->longestAt, 0, 'f', 2);
        text += QString("Went on into another section %1 times\n").arg(pictures->crossings);
        text += h.sound ? QString("Largest gap between picture and sound: %1 ms\n").arg(h.soundOffset * 1000, 0, 'f', 0)
                        : QString("No sound was played\n");
        if (!player.error().isEmpty()) text += player.error() + "\n";
        QFile f(reportPath);
        const bool ok = f.open(QIODevice::WriteOnly | QIODevice::Text) && f.write(text.toUtf8()) > 0;
        QCoreApplication::exit(ok && player.loaded() && pictures->longest > 0 ? 0 : 1);
    };
    QObject::connect(&player, &Player::clipChanged, &player, [&player, report, seconds, finish, begun = false]() mutable {
        if (player.loading() || begun) return;
        begun = true;
        player.play();
        QTimer::singleShot(int(seconds * 1000), &player, [report, finish] { finish(report); });
    });
    if (!clip.isEmpty()) player.open(QUrl::fromLocalFile(clip));
}

}  // namespace e360
