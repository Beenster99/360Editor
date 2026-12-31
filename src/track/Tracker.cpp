#include "track/Tracker.h"

#include <QCoreApplication>
#include <algorithm>
#include <chrono>
#include <cmath>

namespace e360 {
namespace {

constexpr double kLooksPerSecond = 30;  // of the clip; more would add nothing but time

QString clockText(double s) {
    return QStringLiteral("%1:%2").arg(int(s) / 60).arg(std::fmod(s, 60.0), 4, 'f', 1, QLatin1Char('0'));
}

}  // namespace

Tracker::Tracker(Player* player, Project* project, QObject* parent) : QObject(parent), m_player(player), m_project(project) {
    m_folder = std::filesystem::path((QCoreApplication::applicationDirPath() + "/tracker").toStdU16String());
    if (const auto other = qEnvironmentVariable("E360_TRACKER_DIR"); !other.isEmpty())
        m_folder = std::filesystem::path(other.toStdU16String());
    connect(player, &Player::clipChanged, this, [this] {
        // Another clip, or this one read another way: what was tracked so far belongs to the old one.
        if (m_running) {
            m_discard = true;
            stop();
        }
        setPicking(false);
        if (!m_running) say({}, false);
        emit readyChanged();
    });
    connect(player, &Player::stabilizeChanged, this, &Tracker::readyChanged);
    // Playing or going elsewhere in the clip means the person has moved on.
    connect(player, &Player::playingChanged, this, [this] {
        if (!m_player->playing()) return;
        stop();
        setPicking(false);
    });
    connect(player, &Player::positionChanged, this, [this] { if (!m_showing) stop(); });
}

Tracker::~Tracker() {
    m_cancel = true;
    if (m_thread.joinable()) m_thread.join();
}

void Tracker::say(const QString& message, bool failed) {
    m_message = message;
    m_failed = failed;
    emit stateChanged();
}

void Tracker::setPicking(bool on) {
    on = on && ready() && !m_running;
    if (on == m_picking && !(on && m_person)) return;
    m_picking = on;
    if (on) m_player->pause(), m_person = 0;
    say({}, false);
}

void Tracker::pickFor(int person) {
    setPicking(true);
    if (!m_picking) return;
    m_person = person;
    emit stateChanged();
}

void Tracker::pick(double x0, double y0, double x1, double y1) {
    const SphereView* view = m_player->view();
    if (!m_picking || !view) return;
    std::vector<Direction> prompt;
    const bool click = std::hypot(x1 - x0, y1 - y0) < 8;
    if (click) x1 = x0, y1 = y0;
    const double corners[4][2] = {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}};
    for (const auto& c : corners) {
        if (const auto d = view->directionAt(c[0], c[1])) prompt.push_back(*d);
        if (click) break;
    }
    if (prompt.empty()) return;  // outside the ball of a crystal ball view
    track(std::move(prompt));
}

void Tracker::track(std::vector<Direction> prompt) {
    if (m_running || !ready()) return;
    if (m_thread.joinable()) m_thread.join();
    m_player->pause();
    Job job;
    job.clip = m_player->file();
    job.folder = m_folder;
    job.reader.sphere.swapLenses = m_player->lensSwapped();
    job.reader.keepOnCard = true;  // only the pictures looked at are fetched
    job.motion = m_player->stabilizer();
    job.prompt = std::move(prompt);
    const auto& shown = m_player->view() ? m_player->view()->shown() : nullptr;
    job.start = shown ? shown->frames.time : m_player->position();
    job.end = m_project->trimEnd();
    if (job.end <= job.start) job.end = m_player->duration();
    job.processor = m_forceProcessor;
    m_start = job.start;
    m_end = job.end;
    m_cancel = m_discard = false;
    m_picking = false;
    m_running = true;
    m_progress = m_subjectHeight = 0;
    m_secondsLeft = -1;
    m_hidden = false;
    m_result = {};
    say({}, false);
    emit progressChanged();
    m_thread = std::thread([this, job = std::move(job)] {
        Result r;
        try {
            r = work(job);
        } catch (const std::exception& e) {
            m_model.reset();  // it may be in any state
            r.error = std::string("Tracking stopped because of a fault: ") + e.what();
        }
        QMetaObject::invokeMethod(this, [this, r = std::move(r)]() mutable {
            m_result = std::move(r);
            onFinished();
        }, Qt::QueuedConnection);
    });
}

void Tracker::stop() {
    if (m_running) m_cancel = true;
}

Tracker::Result Tracker::work(const Job& job) {
    Result r;
    if (!m_model || (job.processor && m_model->device() != "Processor")) {
        m_model.reset();
        m_cardProblem.clear();
        if (!job.processor) m_model = SubjectModel::load(job.folder, true, m_cardProblem);
        if (!m_model) m_model = SubjectModel::load(job.folder, false, r.error);
        if (!m_model) return r;
    }
    r.device = m_model->device();
    r.cardProblem = m_cardProblem;
    auto reader = ClipReader::open(job.clip, job.reader, r.error);
    if (!reader) return r;
    const auto clip = std::make_shared<ClipInfo>(reader->info());
    reader->seek(job.start, true);
    SubjectTracker tracker(*m_model, clip, job.motion);
    const int every = std::max(1, int(std::lround(clip->fps / kLooksPerSecond)));
    std::chrono::steady_clock::time_point begin;
    for (int i = 0; !m_cancel; ++i) {
        const auto frames = reader->next();
        double unused = 0;
        reader->takeAudio(unused);  // or it would pile up
        if (!frames || frames->time > job.end - 0.5 / clip->fps) break;
        if (i % every) continue;
        if (i == 0) begin = std::chrono::steady_clock::now();
        const Sighting s = i == 0 ? tracker.start(*frames, job.prompt) : tracker.next(*frames);
        ++r.looks;
        if (s.seen) r.points.push_back({s.time, s.body, s.size});
        if (r.points.empty()) return r;  // nothing where the person pointed
        r.end = s.time;
        report(*frames, s);
        if (tracker.lost()) {
            r.lost = true;
            r.end = r.points.back().time;
            break;
        }
    }
    r.cancelled = m_cancel;
    r.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
    return r;
}

void Tracker::report(const FrameSet& frames, const Sighting& sighting) {
    std::lock_guard lock(m_mutex);
    const bool waiting = m_news.has_value();
    m_news = News{frames, sighting};
    if (!waiting) QMetaObject::invokeMethod(this, &Tracker::onNews, Qt::QueuedConnection);
}

void Tracker::onNews() {
    std::optional<News> news;
    {
        std::lock_guard lock(m_mutex);
        news = std::exchange(m_news, {});
    }
    if (!news || !m_running || m_cancel) return;
    const Sighting& s = news->sighting;
    if (m_progress <= 0) m_elapsed.start();
    m_progress = std::clamp((s.time - m_start) / std::max(0.01, m_end - m_start), 1e-6, 1.0);
    const double spent = double(m_elapsed.elapsed()) / 1000;
    m_secondsLeft = spent > 3 ? spent * (1 - m_progress) / m_progress : -1;
    m_hidden = !s.seen;
    m_showing = true;
    if (m_player->usingOriginal()) m_player->show(news->frames);
    m_project->showLive(s.body);
    m_showing = false;
    if (const auto* view = m_player->view())
        m_subjectHeight = std::tan(std::min(s.size, 150.0) * M_PI / 360) / halfHeight(view->framedPose());
    emit progressChanged();
}

void Tracker::onFinished() {
    m_thread.join();
    m_running = false;
    {
        std::lock_guard lock(m_mutex);
        m_news.reset();
    }
    const Result& r = m_result;
    if (!r.device.empty()) m_device = r.device;
    if (m_discard) {
        m_project->endLive();
        say({}, false);
    } else if (!r.error.empty()) {
        m_project->endLive();
        say(QString::fromStdString(r.error), true);
    } else if (r.points.empty()) {
        m_project->endLive();
        say(r.cancelled ? QString() : tr("Nothing stood out there. Try dragging a box round the subject."), !r.cancelled);
    } else {
        auto path = std::make_shared<SubjectPath>();
        // Picking again corrects the path from here on. What came before was right.
        if (const auto& old = m_project->here().follow; old && !m_person)
            for (const auto& p : old->path->points)
                if (p.time < r.points.front().time) path->points.push_back(p);
        path->points.insert(path->points.end(), r.points.begin(), r.points.end());
        path->end = r.end;
        m_project->endLive();
        if (m_person) emit trackedPerson(m_person, std::move(path));
        else m_project->setPath(std::move(path));
        if (r.lost)
            say(tr("The subject went out of sight at %1. Go to where it can be seen again, then pick it again.").arg(clockText(r.end)), true);
        else if (m_person) say(r.cancelled ? tr("Stopped at %1. After that, the view stays where the person was last.").arg(clockText(r.end)) : QString(), false);
        else say(r.cancelled ? tr("Stopped at %1. The view follows the subject up to there.").arg(clockText(r.end)) : QString(), false);
        // Back to where it began, ready to play. Not when the person has already gone somewhere else.
        if (!m_player->playing() && std::abs(m_player->position() - r.end) < 1) m_player->seek(r.lost ? r.end : m_start);
    }
    emit progressChanged();
    emit finished();
}

}  // namespace e360
