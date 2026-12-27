#include "speech/VoiceSwitch.h"

#include <QFile>
#include <QScopedValueRollback>
#include <algorithm>
#include <cmath>

namespace e360 {
namespace {

QString pack(const Heard& heard) {
    return QString::fromLatin1(QByteArray(reinterpret_cast<const char*>(heard.data()), qsizetype(heard.size())).toBase64());
}
Heard unpack(const QString& text) {
    const QByteArray bytes = QByteArray::fromBase64(text.toLatin1());
    return {bytes.begin(), bytes.end()};
}

QVariantMap forwards() {
    return {{"yaw", 0.0}, {"pitch", 0.0}, {"roll", 0.0}, {"fov", CameraPose{}.fov}, {"wide", 0.0}, {"body", QVariantList{0.0, 1.0, 0.0}}};
}
QVariantList othersOf(const Section& s) {
    const QVariantList chosen = s.settings.value("speech.others").toList();
    return chosen.isEmpty() ? QVariantList{forwards()} : chosen;
}

Aim aimOf(const QVariantMap& m, bool onCamera) {
    Aim a;
    a.pose = {m["yaw"].toDouble(), m["pitch"].toDouble(), m["roll"].toDouble(), m["fov"].toDouble(), m["wide"].toDouble()};
    if (const QVariantList b = m["body"].toList(); b.size() == 3) a.body = {b[0].toDouble(), b[1].toDouble(), b[2].toDouble()};
    a.onCamera = onCamera;
    if (const QVariantList p = m["path"].toList(); p.size() >= 4) {
        auto path = std::make_shared<SubjectPath>();
        for (qsizetype i = 0; i + 3 < p.size(); i += 4)
            path->points.push_back({p[i].toDouble(), {p[i + 1].toDouble(), p[i + 2].toDouble(), p[i + 3].toDouble()}});
        path->end = path->points.back().time;
        a.path = std::move(path);
    }
    return a;
}

QString inWords(const QVariantMap& m) {
    const CameraPose p = aimOf(m, false).pose;
    if (p.wide >= 1) return p.wide > 1.5 ? VoiceSwitch::tr("Crystal ball") : VoiceSwitch::tr("Tiny planet");
    if (p.pitch > 50) return VoiceSwitch::tr("Up");
    if (p.pitch < -50) return VoiceSwitch::tr("Down");
    const QString names[] = {VoiceSwitch::tr("Forwards"), VoiceSwitch::tr("Front right"), VoiceSwitch::tr("Right"), VoiceSwitch::tr("Back right"),
                             VoiceSwitch::tr("Backwards"), VoiceSwitch::tr("Back left"), VoiceSwitch::tr("Left"), VoiceSwitch::tr("Front left")};
    return names[(int(std::lround(p.yaw / 45)) % 8 + 8) % 8];
}

}  // namespace

VoiceSwitch::VoiceSwitch(Player* player, Project* project, QObject* parent) : QObject(parent), m_player(player), m_project(project) {
    connect(project, &Project::changed, this, [this] {
        // What was said about the last keyframes no longer holds once something else has changed.
        if (!m_making && !m_running) m_message.clear();
        emit changed();
    });
    connect(player, &Player::clipChanged, this, &VoiceSwitch::changed);
    connect(player, &Player::stabilizeChanged, this, &VoiceSwitch::changed);
}

VoiceSwitch::~VoiceSwitch() {
    m_cancel = true;
    if (m_thread.joinable()) m_thread.join();
}

void VoiceSwitch::say(const QString& message, bool failed) {
    m_message = message;
    m_failed = failed;
    emit changed();
}

QVariantMap VoiceSwitch::settingsOf(const Section& s) {
    const TurnSettings usual;
    const auto of = [&](const char* name, const QVariant& fallback) { return s.settings.value(QStringLiteral("speech.") + name, fallback); };
    return {{"sensitivity", of("sensitivity", 0.5)}, {"before", of("before", usual.before)}, {"turn", of("turn", usual.turn)}, {"cut", of("cut", false)},
            {"pause", of("pause", usual.pause)}, {"shortest", of("shortest", usual.shortest)}, {"longest", of("longest", usual.longest)}};
}

std::vector<Speech> VoiceSwitch::speechOf(const Section& s) {
    return speechIn(unpack(s.settings.value("speech.heard").toString()), settingsOf(s)["sensitivity"].toDouble());
}

bool VoiceSwitch::isOff(const Section& s, const Speech& w) {
    for (const QVariant& t : s.settings.value("speech.off").toList())
        if (t.toDouble() >= w.start && t.toDouble() < w.end) return true;
    return false;
}

bool VoiceSwitch::heard() const { return m_project->here().settings.contains("speech.heard"); }

int VoiceSwitch::count() const {
    int n = 0;
    const Section& s = m_project->here();
    for (const Speech& w : speechOf(s)) n += w.end > m_project->trimStart() && w.start < m_project->trimEnd() && !isOff(s, w);
    return n;
}

double VoiceSwitch::seconds() const {
    double sum = 0;
    const Section& s = m_project->here();
    for (const Speech& w : speechOf(s))
        if (!isOff(s, w)) sum += std::max(0.0, std::min(w.end, m_project->trimEnd()) - std::max(w.start, m_project->trimStart()));
    return sum;
}

QVariantList VoiceSwitch::stretches() const {
    QVariantList out;
    const auto add = [&](const Section& s, int section, double from, double to) {
        for (const Speech& w : speechOf(s)) {
            if (w.end <= from || w.start >= to) continue;
            out << QVariantMap{{"start", m_project->onTimelineOf(section, std::max(from, w.start))}, {"end", m_project->onTimelineOf(section, std::min(to, w.end))},
                               {"section", section}, {"time", (w.start + w.end) / 2}, {"off", isOff(s, w)}, {"mine", section == m_project->sectionIndex()}};
        }
    };
    if (m_project->previewing()) add(m_project->here(), -1, 0, m_player->duration());
    else
        for (int i = 0; i < m_project->sectionCount(); ++i) {
            const Section& s = m_project->state().sections[size_t(i)];
            add(s, i, s.trimStart, m_project->endOfSection(i));
        }
    return out;
}

QString VoiceSwitch::speaker() const {
    const QVariantMap m = m_project->setting("speech.speaker").toMap();
    return m.isEmpty() ? QString() : m.contains("path") ? tr("The tracked subject") : inWords(m);
}

QStringList VoiceSwitch::others() const {
    QStringList out;
    for (const QVariant& v : othersOf(m_project->here())) out << inWords(v.toMap());
    return out;
}

void VoiceSwitch::listen() {
    if (m_running || !m_player->loaded() || m_player->loading()) return;
    const QString clip = m_project->here().clip;
    if (m_known.contains(clip)) return set("heard", m_known[clip]);
    if (m_thread.joinable()) m_thread.join();
    m_cancel = false;
    m_running = true;
    m_progress = 0;
    say({}, false);
    emit progressChanged();
    m_thread = std::thread([this, clip] {
        QFile file(":/speech/silero_vad_16k.onnx");
        const QByteArray model = file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
        std::string error;
        auto heard = findSpeech(std::filesystem::path(clip.toStdU16String()), {model.constData(), size_t(model.size())}, m_cancel, [this](double done) {
            QMetaObject::invokeMethod(this, [this, done] {
                m_progress = done;
                emit progressChanged();
            }, Qt::QueuedConnection);
        }, error);
        QMetaObject::invokeMethod(this, [this, clip, heard = std::move(heard), error] { onListened(clip, heard, error); }, Qt::QueuedConnection);
    });
}

void VoiceSwitch::stop() {
    if (m_running) m_cancel = true;
}

void VoiceSwitch::onListened(const QString& clip, std::optional<Heard> heard, const std::string& error) {
    m_thread.join();
    m_running = false;
    if (heard) {
        m_known[clip] = pack(*heard);
        // The person may have gone to another clip meanwhile. Then the answer waits until they ask there again.
        if (m_project->here().clip == clip) set("heard", m_known[clip]);
    }
    say(QString::fromStdString(error), !error.empty());
}

void VoiceSwitch::set(const QString& name, const QVariant& value) { m_project->setSetting("speech." + name, value); }

QVariantMap VoiceSwitch::viewNow() const {
    const SphereView* view = m_player->view();
    if (!view) return {};
    const CameraPose& p = view->pose();
    const auto m = poseMatrix(p);
    const Rotation& r = view->bodyFromView();
    QVariantList body;
    for (size_t i = 0; i < 3; ++i) body << r[i * 3] * m[1] + r[i * 3 + 1] * m[4] + r[i * 3 + 2] * m[7];
    return {{"yaw", p.yaw}, {"pitch", p.pitch}, {"roll", p.roll}, {"fov", p.fov}, {"wide", p.wide}, {"body", body}};
}

void VoiceSwitch::speakerHere() {
    if (const QVariantMap now = viewNow(); !now.isEmpty()) set("speaker", now);
}

void VoiceSwitch::speakerTracked() {
    const auto& follow = m_project->here().follow;
    QVariantMap now = viewNow();
    if (!follow || now.isEmpty()) return;
    QVariantList path;
    double last = -1;
    for (const auto& p : follow->path->points) {
        if (p.time < last + 0.2) continue;  // often enough for someone who stays with the camera
        last = p.time;
        path << p.time;
        for (double v : p.direction) path << std::round(v * 1e4) / 1e4;
    }
    now["path"] = path;
    set("speaker", now);
}

void VoiceSwitch::addOther() {
    const QVariantMap now = viewNow();
    if (now.isEmpty()) return;
    QVariantList all = othersOf(m_project->here());
    all << now;
    set("others", all);
}

void VoiceSwitch::removeOther(int index) {
    QVariantList all = othersOf(m_project->here());
    if (index < 0 || index >= all.size() || all.size() < 2) return;
    all.removeAt(index);
    set("others", all);
}

void VoiceSwitch::toggle(double time) {
    const Section& s = m_project->here();
    for (const Speech& w : speechOf(s)) {
        if (time < w.start || time >= w.end) continue;
        QVariantList off;
        for (const QVariant& t : s.settings.value("speech.off").toList())
            if (t.toDouble() < w.start || t.toDouble() >= w.end) off << t;
        if (!isOff(s, w)) off << time;
        return set("off", off);
    }
}

// The speaker rides along with the camera.
std::optional<Aim> VoiceSwitch::speakerOf(const Section& s) {
    const QVariantMap who = s.settings.value("speech.speaker").toMap();
    return who.isEmpty() ? std::nullopt : std::optional(aimOf(who, true));
}

VoiceSwitch::Plan VoiceSwitch::plan() const {
    const Section& s = m_project->here();
    const QVariantMap chosen = settingsOf(s);
    Plan p;
    p.how.before = chosen["before"].toDouble();
    p.how.turn = chosen["cut"].toBool() ? 0 : chosen["turn"].toDouble();
    p.how.pause = chosen["pause"].toDouble();
    p.how.shortest = chosen["shortest"].toDouble();
    p.how.longest = chosen["longest"].toDouble();
    if (p.how.turn <= 0) p.how.before = std::min(p.how.before, 0.3);  // a cut needs no run-up
    for (const Speech& w : speechOf(s))
        if (!isOff(s, w)) p.speech.push_back(w);
    p.speaker = speakerOf(s);
    // Other views are steadied like any other, and so stay with the way the camera travels, except where stabilisation
    // keeps facing one way.
    for (const QVariant& v : othersOf(s)) p.views.push_back(aimOf(v.toMap(), s.stabilize.lockDirection));
    return p;
}

void VoiceSwitch::make() {
    const Section& s = m_project->here();
    const Plan p = plan();
    if (!ready() || !heard() || !p.speaker) return;
    const double frame = m_player->fps() > 0 ? 1 / m_player->fps() : 1.0 / 30, start = m_project->trimStart(), end = m_project->trimEnd();
    const auto shots = planShots(p.speech, start, end, int(p.views.size()), p.how);
    CameraTrack track = directShots(shots, std::max(start, end - frame), frame, *p.speaker, p.views, p.how, m_player->stabilizer().get(), s.stabilize);
    for (const Keyframe& k : s.track.keys)
        if (k.time < start - frame / 2 || k.time > end - frame / 2) track.insert(k);
    const int turns = int(std::count_if(shots.begin(), shots.end(), [](const Shot& x) { return x.view == Shot::kSpeaker; }));
    const int keys = int(track.keys.size());
    {
        const QScopedValueRollback guard(m_making, true);
        m_project->setTrack(std::move(track));
    }
    say(turns == 0   ? tr("Nobody speaks in this part, so the view never turns.")
        : turns == 1 ? tr("Done. The view turns to the speaker once, with %1 keyframes.").arg(keys)
                     : tr("Done. The view turns to the speaker %1 times, with %2 keyframes.").arg(turns).arg(keys), false);
}

}  // namespace e360
