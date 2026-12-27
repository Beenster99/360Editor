#include "reframe/TravelView.h"

#include "reframe/Travel.h"

#include <QScopedValueRollback>
#include <algorithm>

namespace e360 {

TravelView::TravelView(Player* player, Project* project, QObject* parent) : QObject(parent), m_player(player), m_project(project) {
    connect(project, &Project::changed, this, [this] {
        if (!m_running && !m_applying) m_message.clear();
        emit changed();
    });
    connect(player, &Player::stabilizeChanged, this, &TravelView::changed);
}

TravelView::~TravelView() {
    m_cancel = true;
    if (m_thread.joinable()) m_thread.join();
}

void TravelView::say(const QString& message, bool failed) {
    m_message = message;
    m_failed = failed;
    emit changed();
}

void TravelView::stop() {
    if (m_running) m_cancel = true;
}

void TravelView::find() {
    if (m_running || !ready()) return;
    if (m_thread.joinable()) m_thread.join();
    m_player->pause();
    std::filesystem::path file = m_player->file();
    if (const auto small = findProxy(file)) file = *small;  // quicker to read, and sharp enough for this
    ReaderOptions options;
    options.sphere.swapLenses = m_player->lensSwapped();
    options.keepOnCard = true;  // only the pictures looked at are fetched
    const auto motion = m_player->stabilizer();
    const double start = m_project->trimStart(), end = m_project->trimEnd();
    const Section section = m_project->here();
    m_cancel = false;
    m_running = true;
    m_progress = 0;
    say({}, false);
    emit progressChanged();
    m_thread = std::thread([this, file, options, motion, start, end, section] {
        std::string error;
        std::shared_ptr<const SubjectPath> path;
        try {
            if (auto reader = ClipReader::open(file, options, error)) {
                const ClipInfo clip = reader->info();
                reader->seek(start, true);
                std::vector<Travel::Heading> found;
                Travel::Round before;
                double next = start, first = -1;  // of the look that waits for its second picture
                while (!m_cancel) {
                    const auto frames = reader->next();
                    double unused = 0;
                    reader->takeAudio(unused);  // or it would pile up
                    if (!frames || frames->time > end) break;
                    const double t = frames->time, close = 0.5 / clip.fps;
                    if (first < 0 && t >= next - close) {
                        before = Travel::look(clip, *frames, Travel::world(*motion, t));
                        first = t;
                        next = std::max(next + Travel::kEvery, t + Travel::kApart);
                    } else if (first >= 0 && t >= first + Travel::kApart - close) {
                        if (auto h = Travel::between(before, Travel::look(clip, *frames, Travel::world(*motion, t)))) {
                            h->time = (first + t) / 2;
                            found.push_back(*h);
                        }
                        first = -1;
                        QMetaObject::invokeMethod(this, [this, done = (t - start) / std::max(0.1, end - start)] {
                            m_progress = std::clamp(done, 0.0, 1.0);
                            emit progressChanged();
                        }, Qt::QueuedConnection);
                    }
                }
                if (!m_cancel) path = Travel::path(std::move(found), start, end, *motion);
            }
        } catch (const std::exception& e) {
            error = std::string("Looking through the clip stopped because of a fault: ") + e.what();
        }
        QMetaObject::invokeMethod(this, [this, path, error, section] {
            m_thread.join();
            m_running = false;
            const Section& now = m_project->here();
            // The person may have gone to another clip meanwhile.
            const bool same = now.clip == section.clip && now.trimStart == section.trimStart && now.trimEnd == section.trimEnd && now.lensSwapped == section.lensSwapped;
            if (!error.empty()) say(QString::fromStdString(error), true);
            else if (m_cancel || !same) say({}, false);
            else if (!path) say(tr("Could not tell which way this clip travels. It has to move for this to work."), true);
            else {
                {
                    const QScopedValueRollback guard(m_applying, true);
                    m_project->setPath(path, true);
                }
                say(tr("The view looks where you are going. Turn it to look a little to one side."), false);
            }
            emit finished();
        }, Qt::QueuedConnection);
    });
}

}  // namespace e360
