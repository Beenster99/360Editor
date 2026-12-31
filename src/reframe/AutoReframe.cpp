#include "reframe/AutoReframe.h"

#include <QCoreApplication>
#include <QScopedValueRollback>
#include <algorithm>
#include <cmath>

namespace e360 {

AutoReframe::AutoReframe(Player* player, Project* project, VoiceSwitch* voice, QObject* parent)
    : QObject(parent), m_player(player), m_project(project), m_voice(voice) {
    m_folder = std::filesystem::path((QCoreApplication::applicationDirPath() + "/tracker").toStdU16String());
    if (const auto other = qEnvironmentVariable("E360_TRACKER_DIR"); !other.isEmpty())
        m_folder = std::filesystem::path(other.toStdU16String());
    connect(project, &Project::changed, this, [this] {
        if (!m_making && !m_running) m_message.clear();
        emit changed();
    });
    connect(voice, &VoiceSwitch::changed, this, &AutoReframe::changed);
}

AutoReframe::~AutoReframe() {
    m_cancel = true;
    if (m_thread.joinable()) m_thread.join();
}

void AutoReframe::say(const QString& message, bool failed) {
    m_message = message;
    m_failed = failed;
    emit changed();
}

QVariantMap AutoReframe::settings() const {
    const auto of = [&](const char* name, const QVariant& usual) { return m_project->setting(QStringLiteral("reframe.") + name, usual); };
    return {{"people", of("people", true)}, {"riders", of("riders", true)}, {"vehicles", of("vehicles", false)}, {"animals", of("animals", true)},
            {"me", of("me", true)}, {"speech", of("speech", true)}, {"lively", of("lively", 0.5)}};
}

bool AutoReframe::looked() const {
    return !m_view.clip.isEmpty() && m_view.clip == m_project->here().clip && m_view.start <= m_project->trimStart() + 0.1 && m_view.end >= m_project->trimEnd() - 0.1;
}

int AutoReframe::carrierIn(const View& view) const {
    // Where they said they are settles it.
    if (const auto speakers = m_voice->plan().speakers; !speakers.empty()) {
        const Aim* me = &speakers.front();
        int best = -1;
        double most = 2;
        for (size_t i = 0; i < view.subjects.size(); ++i) {
            const Subject& s = view.subjects[i];
            if (s.kind != Kind::Person && s.kind != Kind::Rider) continue;
            const bool near = std::all_of(s.points.begin(), s.points.end(), [&](const auto& p) { return angleBetween(p.direction, me->body) < 0.45; });
            if (near && s.end() - s.start() > most) most = s.end() - s.start(), best = int(i);
        }
        if (best >= 0) return best;
    }
    return carrier(view.subjects, view.start, view.end);
}

QString AutoReframe::found() const {
    if (!looked()) return {};
    std::array<int, kKindCount> n{};
    const int me = carrierIn(m_view);
    for (int i = 0; i < int(m_view.subjects.size()); ++i)
        if (i != me) ++n[size_t(m_view.subjects[size_t(i)].kind)];
    QStringList parts;
    if (me >= 0) parts << tr("you");
    const auto count = [&](Kind kind, const QString& one, const QString& many) {
        if (const int c = n[size_t(kind)]) parts << (c == 1 ? one : many.arg(c));
    };
    count(Kind::Person, tr("1 person"), tr("%1 people"));
    count(Kind::Rider, tr("1 bike"), tr("%1 bikes"));
    count(Kind::Vehicle, tr("1 car or lorry"), tr("%1 cars or lorries"));
    count(Kind::Animal, tr("1 animal"), tr("%1 animals"));
    return parts.isEmpty() ? tr("Nobody and nothing stood out.") : tr("Seen: %1.").arg(parts.join(", "));
}

void AutoReframe::suggest() {
    if (m_running || !ready()) return;
    if (looked()) return make();
    if (m_thread.joinable()) m_thread.join();
    m_player->pause();
    Job job;
    job.clip = m_player->file();
    if (const auto small = findProxy(job.clip)) job.clip = *small;  // quicker to read, and sharp enough for this
    job.folder = m_folder;
    job.reader.sphere.swapLenses = m_player->lensSwapped();
    job.reader.keepOnCard = true;  // only the pictures looked at are fetched
    job.motion = m_player->stabilizer();
    job.start = m_project->trimStart();
    job.end = m_project->trimEnd();
    job.processor = m_forceProcessor;
    const QString clip = m_project->here().clip;
    m_cancel = false;
    m_running = true;
    m_progress = 0;
    m_secondsLeft = -1;
    say({}, false);
    emit progressChanged();
    m_thread = std::thread([this, job, clip] {
        View view{clip, job.start, job.end, {}};
        std::string error;
        try {
            view.subjects = work(job, error);
        } catch (const std::exception& e) {
            m_finder.reset();  // it may be in any state
            error = std::string("Looking through the clip stopped because of a fault: ") + e.what();
        }
        QMetaObject::invokeMethod(this, [this, view = std::move(view), error]() mutable {
            m_thread.join();
            m_running = false;
            if (m_finder) m_device = m_finder->device();
            const bool done = error.empty() && !m_cancel;
            if (done) m_view = std::move(view);
            say(QString::fromStdString(error), !error.empty());
            // The person may have gone to another clip meanwhile, or trimmed it wider.
            if (done && looked()) make();
            emit finished();
        }, Qt::QueuedConnection);
    });
}

void AutoReframe::stop() {
    if (m_running) m_cancel = true;
}

std::vector<Subject> AutoReframe::work(const Job& job, std::string& error) {
    if (!m_finder || (job.processor && m_finder->device() != "Processor")) {
        m_finder.reset();
        std::string cardProblem;
        if (!job.processor) m_finder = ThingFinder::load(job.folder, true, cardProblem);
        if (!m_finder) m_finder = ThingFinder::load(job.folder, false, error);
        if (!m_finder) return {};
    }
    auto reader = ClipReader::open(job.clip, job.reader, error);
    if (!reader) return {};
    const ClipInfo clip = reader->info();
    reader->seek(job.start, true);
    Lookout lookout;
    QMetaObject::invokeMethod(this, [this] { m_elapsed.start(); }, Qt::QueuedConnection);
    double next = job.start;
    while (!m_cancel) {
        const auto frames = reader->next();
        double unused = 0;
        reader->takeAudio(unused);  // or it would pile up
        if (!frames || frames->time > job.end) break;
        if (frames->time < next - 0.5 / clip.fps) continue;
        next += Lookout::kEvery;
        const Rotation level = job.motion ? job.motion->bodyFromView(frames->time, {false, true, false, 0}) : kNoRotation;
        lookout.add(frames->time, Lookout::look(*m_finder, clip, *frames, level));
        QMetaObject::invokeMethod(this, [this, done = (frames->time - job.start) / std::max(0.1, job.end - job.start)] {
            m_progress = std::clamp(done, 0.0, 1.0);
            const double spent = double(m_elapsed.elapsed()) / 1000;
            m_secondsLeft = spent > 3 && m_progress > 0.01 ? spent * (1 - m_progress) / m_progress : -1;
            emit progressChanged();
        }, Qt::QueuedConnection);
    }
    return lookout.subjects();
}

void AutoReframe::make() {
    const Section& s = m_project->here();
    const VoiceSwitch::Plan plan = m_voice->plan();
    const QVariantMap chosen = settings();
    Taste taste;
    taste.kinds = {chosen["people"].toBool(), chosen["riders"].toBool(), chosen["vehicles"].toBool(), chosen["animals"].toBool()};
    taste.carrier = chosen["me"].toBool();
    taste.lively = chosen["lively"].toDouble();
    taste.shortest = std::max(plan.how.shortest, plan.how.turn + 0.5);
    const int me = carrierIn(m_view);
    const double frame = m_player->fps() > 0 ? 1 / m_player->fps() : 1.0 / 30, start = m_project->trimStart(), end = m_project->trimEnd();

    // Speech comes first. What to show in between is chosen from what was seen.
    const bool talk = chosen["speech"].toBool() && !plan.speakers.empty();
    const auto outline = planShots(talk ? plan.speech : std::vector<Speech>{}, start, end, 1, plan.how);
    std::vector<Shot> shots;
    std::vector<Aim> aims{plan.views.front()};
    int looks = 0;
    for (size_t i = 0; i < outline.size(); ++i) {
        if (outline[i].onSpeaker()) {
            shots.push_back(outline[i]);
            continue;
        }
        for (const Choice& c : chooseShots(m_view.subjects, me, outline[i].start, i + 1 < outline.size() ? outline[i + 1].start : end, taste)) {
            if (c.subject == Choice::kAhead) {
                shots.push_back({0, c.start});
                continue;
            }
            const Subject& subject = m_view.subjects[size_t(c.subject)];
            auto path = std::make_shared<SubjectPath>();
            path->points = subject.points;
            path->end = subject.end();
            std::vector<double> sizes;
            for (const auto& p : subject.points)
                if (p.time >= c.start - 1 && p.time <= c.start + taste.longest) sizes.push_back(p.size);
            if (sizes.empty()) sizes.push_back(20);
            std::nth_element(sizes.begin(), sizes.begin() + ptrdiff_t(sizes.size() / 2), sizes.end());
            Aim aim;
            aim.pose.fov = c.subject == me ? std::clamp(sizes[sizes.size() / 2] * 1.6, 75.0, 100.0) : std::clamp(sizes[sizes.size() / 2] * 3, 50.0, 95.0);
            aim.path = std::move(path);
            aim.onCamera = true;
            shots.push_back({int(aims.size()), c.start});
            aims.push_back(std::move(aim));
            ++looks;
        }
    }
    CameraTrack track = directShots(shots, std::max(start, end - frame), frame, plan.speakers, aims, plan.how, m_player->stabilizer().get(), s.stabilize);
    for (const Keyframe& k : s.track.keys)
        if (k.time < start - frame / 2 || k.time > end - frame / 2) track.insert(k);
    const int keys = int(track.keys.size()), talks = int(std::count_if(shots.begin(), shots.end(), [](const Shot& x) { return x.view == Shot::kSpeaker; }));
    {
        const QScopedValueRollback guard(m_making, true);
        m_project->setTrack(std::move(track));
    }
    QString text = looks == 0 ? tr("Done. The view stays ahead, as nothing else was worth a look.") : looks == 1 ? tr("Done. The view looks away from the road once.") : tr("Done. The view looks away from the road %1 times.").arg(looks);
    if (talks) text += " " + (talks == 1 ? tr("It turns to you once when you speak.") : tr("It turns to you %1 times when you speak.").arg(talks));
    say(text + " " + tr("%1 keyframes.").arg(keys), false);
}

}  // namespace e360
