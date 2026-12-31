#include "beat/Rhythm.h"

#include <QFile>
#include <algorithm>
#include <cmath>

namespace e360 {

Rhythm::Rhythm(Project* project, QObject* parent) : QObject(parent), m_project(project) {
    m_pool.setMaxThreadCount(1);
    connect(project, &Project::changed, this, &Rhythm::look);
}

Rhythm::~Rhythm() {
    m_cancel = true;
    m_pool.waitForDone();
}

const Music* Rhythm::musicAt(int i) const {
    const auto& music = m_project->state().music;
    return i < 0 || i >= int(music.size()) ? nullptr : &music[size_t(i)];
}

const Rhythm::Found* Rhythm::foundFor(int i) const {
    const Music* m = musicAt(i);
    if (!m || !m->beat) return nullptr;
    const auto it = m_found.find(m->file);
    return it == m_found.end() || !it->second.known ? nullptr : &it->second;
}

bool Rhythm::running() const {
    const Music* m = musicAt(m_project->music());
    return m && m->beat && !foundFor(m_project->music()) && m_project->soundOf(m_project->music());
}

QString Rhythm::problem() const {
    const Found* f = foundFor(m_project->music());
    return f ? f->error : QString();
}

double Rhythm::tempo() const {
    const Found* f = foundFor(m_project->music());
    return f ? f->beats.tempo() * std::pow(2, musicAt(m_project->music())->beatRate) : 0;
}

int Rhythm::perBar() const {
    const Found* f = foundFor(m_project->music());
    if (!f) return 0;
    const Beats b = f->beats.counted(musicAt(m_project->music())->beatRate, 0);
    std::map<int, int> counts;
    int since = 0;
    for (size_t i = 0; i < b.times.size(); ++i, ++since)
        if (b.first[i]) ++counts[since], since = 0;
    int best = 0, most = 0;
    for (const auto& [beats, times] : counts)
        if (beats > 0 && times > most) best = beats, most = times;
    return best;
}

Beats Rhythm::onTimeline(int i) const {
    Beats out;
    const Found* f = foundFor(i);
    const auto sound = m_project->soundOf(i);
    if (!f || !sound) return out;
    const Music& m = *musicAt(i);
    // Music that stops with the video would go on if the video got longer.
    const double left = std::max(0.0, sound->seconds() - m.from), length = m.seconds < 0 ? left : std::min(m.seconds, left);
    const Beats all = f->beats.counted(m.beatRate, m.beatShift);
    for (size_t k = 0; k < all.times.size(); ++k) {
        const double t = all.times[k] - m.from;
        if (t < 0 || t > length) continue;
        out.times.push_back(m.start + t);
        out.first.push_back(all.first[k]);
    }
    return out;
}

std::vector<double> Rhythm::times(int i, bool bars) const {
    const Beats b = onTimeline(i);
    return bars ? b.bars() : b.times;
}

double Rhythm::snap(double time, double within, int except) const {
    double best = time, off = within;
    for (int i = 0; i < int(m_beats.size()); ++i) {
        if (i == except) continue;
        const QVariantList times = m_beats[i].toMap()["times"].toList();
        auto it = std::lower_bound(times.begin(), times.end(), time, [](const QVariant& a, double b) { return a.toDouble() < b; });
        if (it != times.begin()) --it;
        for (int k = 0; k < 2 && it != times.end(); ++k, ++it)
            if (const double d = std::abs(it->toDouble() - time); d < off) best = it->toDouble(), off = d;
    }
    return best;
}

// Listens to whatever the person wants the beat of and that hasn't been listened to.
void Rhythm::look() {
    const auto& music = m_project->state().music;
    if (m_project->music() != m_about && !m_message.isEmpty()) say({});
    if (m_listening.isEmpty()) {
        for (int i = 0; i < int(music.size()); ++i) {
            const Music& m = music[size_t(i)];
            const auto sound = m_project->soundOf(i);
            if (!m.beat || !sound || m_found[m.file].known) continue;
            listen(m.file, sound);
            break;
        }
    } else if (std::none_of(music.begin(), music.end(), [&](const Music& m) { return m.beat && m.file == m_listening; })) {
        m_cancel = true;  // nobody wants to know any more
    }
    QVariantList beats;
    for (int i = 0; i < int(music.size()); ++i) {
        const Beats b = onTimeline(i);
        QVariantList times, bars;
        for (size_t k = 0; k < b.times.size(); ++k) times << b.times[k], bars << int(b.first[k]);
        beats << QVariantMap{{"times", times}, {"bars", bars}};
    }
    if (beats != m_beats) {
        m_beats = std::move(beats);
        emit beatsChanged();
    }
    emit changed();
}

void Rhythm::listen(const QString& file, std::shared_ptr<const SoundFile> sound) {
    m_listening = file;
    m_cancel = false;
    m_progress = 0;
    emit progressChanged();
    m_pool.start([this, file, sound = std::move(sound)] {
        QFile model(":/beat/beat_this_small.onnx");
        const QByteArray bytes = model.open(QIODevice::ReadOnly) ? model.readAll() : QByteArray();
        std::string error;
        auto beats = findBeats(*sound, {bytes.constData(), size_t(bytes.size())}, m_cancel, [this](double p) {
            QMetaObject::invokeMethod(this, [this, p] { m_progress = p; emit progressChanged(); }, Qt::QueuedConnection);
        }, error);
        QMetaObject::invokeMethod(this, [this, file, beats = std::move(beats), error] {
            m_listening.clear();
            if (beats || !error.empty()) m_found[file] = {true, beats.value_or(Beats{}), QString::fromStdString(error)};
            look();
        }, Qt::QueuedConnection);
    });
}

void Rhythm::say(const QString& message) {
    m_message = message;
    m_about = m_project->music();
    emit messageChanged();
}

std::vector<Room> Rhythm::rooms(bool stretchEmpty) const {
    std::vector<Room> out;
    const auto& sections = m_project->state().sections;
    for (int i = 0; i < m_project->mainCount(); ++i) {
        const Section& s = sections[size_t(i)];
        const double end = m_project->endOfSection(i), a_second = 2 / (s.speed.start + s.speed.end);
        // Space may grow to bring the next clip onto the beat, but isn't one of the sections to make even.
        if (isEmpty(s) && !stretchEmpty) {
            out.push_back({end - s.trimStart, 0, 0});
            continue;
        }
        out.push_back({(end - s.trimStart) * a_second, s.trimStart * a_second, std::max(0.0, m_project->facts(s.clip).duration - end) * a_second});
    }
    return out;
}

void Rhythm::stretch(const std::vector<Nudge>& by, const QString& none) {
    std::vector<double> ends;
    for (int i = 0; i < int(by.size()); ++i) ends.push_back(m_project->endOfSection(i));
    int changed = 0;
    m_project->changeSections([&](std::vector<Section>& sections) {
        for (size_t i = 0; i < std::min(sections.size(), by.size()); ++i) {
            Section& s = sections[i];
            const double speed = (s.speed.start + s.speed.end) / 2;
            if (std::abs(by[i].before) + std::abs(by[i].after) < 0.001) continue;  // less than anyone sees
            ++changed;
            const double whole = m_project->facts(s.clip).duration, end = ends[i] + by[i].after * speed;
            s.trimStart = std::max(0.0, s.trimStart - by[i].before * speed);
            if (by[i].after != 0) s.trimEnd = end > whole - 1e-4 ? -1 : end;
        }
    });
    say(changed == 0 ? none : changed == 1 ? tr("One section changed.") : tr("%1 sections changed.").arg(changed));
}

void Rhythm::moveCuts(bool toBars) {
    const auto to = times(m_project->music(), toBars);
    if (to.empty()) return;
    stretch(cutsToBeat(to, rooms(true)), tr("Nothing to change: every cut near the music is on the beat, or its clip has no more footage."));
}

void Rhythm::evenSections(int count, bool ofBars) {
    const auto to = times(m_project->music(), ofBars);
    if (to.empty()) return;
    stretch(e360::evenSections(to, rooms(false), count), tr("Nothing to change: the sections have this length already, or their clips have no more footage."));
}

void Rhythm::moveKeyframes() {
    const auto to = times(m_project->music(), false);
    if (to.empty()) return;
    std::vector<std::vector<double>> moved;
    int changed = 0, kept = 0;
    const auto& sections = m_project->state().sections;
    double start = 0;
    for (int i = 0; i < int(sections.size()); ++i) {
        const Section& s = sections[size_t(i)];
        if (i >= m_project->mainCount()) start = s.at;
        const double last = m_project->endOfSection(i), end = m_project->onTimelineOf(i, last);
        const Pace pace = s.speed.plain() ? Pace() : Pace(s.trimStart, last, s.speed);
        std::vector<double> times, all;
        for (const Keyframe& k : s.track.keys) times.push_back(m_project->onTimelineOf(i, k.time));
        const auto on = movesToBeat(to, times, start, end);
        for (size_t k = 0; k < times.size(); ++k) {
            const bool moves = std::abs(on[k] - times[k]) > 0.001;
            changed += moves;
            kept += !moves && times[k] >= start && times[k] <= end;
            all.push_back(moves ? pace.clip(on[k] - start + s.trimStart) : s.track.keys[k].time);
        }
        moved.push_back(std::move(all));
        start = end;
    }
    m_project->changeSections([&](std::vector<Section>& all) {
        for (size_t i = 0; i < all.size(); ++i)
            for (size_t k = 0; k < all[i].track.keys.size(); ++k) all[i].track.keys[k].time = moved[i][k];
    });
    say(changed == 0 ? (kept ? tr("No keyframe needed to move.") : tr("There are no keyframes on the timeline."))
                     : changed == 1 ? tr("One keyframe moved.") : tr("%1 keyframes moved.").arg(changed));
}

}  // namespace e360
