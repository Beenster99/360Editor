#include "speech/VoiceSwitch.h"

#include <QCoreApplication>
#include <QFile>
#include <QScopedValueRollback>
#include <algorithm>
#include <cmath>
#include <list>
#include <utility>

namespace e360 {
namespace {

QString pack(const Heard& heard) {
    return QString::fromLatin1(QByteArray(reinterpret_cast<const char*>(heard.data()), qsizetype(heard.size())).toBase64());
}
Heard unpack(const QString& text) {
    const QByteArray bytes = QByteArray::fromBase64(text.toLatin1());
    return {bytes.begin(), bytes.end()};
}

// Two bytes of time and one for each number.
QString pack(const VoiceLooks& looks) {
    QByteArray bytes;
    for (const VoiceLook& l : looks) {
        const int step = int(std::lround(l.time / (kVoiceStep / 2)));
        for (const int byte : {step & 255, step >> 8 & 255, step >> 16 & 255, int(l.side)}) bytes.append(char(byte));
        bytes.append(reinterpret_cast<const char*>(l.like.data()), qsizetype(l.like.size()));
    }
    return QString::fromLatin1(bytes.toBase64());
}
VoiceLooks unpackVoices(const QString& text) {
    const QByteArray bytes = QByteArray::fromBase64(text.toLatin1());
    constexpr qsizetype kEach = 4 + qsizetype(VoiceLook::kSize);
    VoiceLooks out;
    for (qsizetype i = 0; i + kEach <= bytes.size(); i += kEach) {
        const auto at = [&](qsizetype k) { return int(uint8_t(bytes[i + k])); };
        VoiceLook l;
        l.time = (at(0) + at(1) * 256 + at(2) * 65536) * (kVoiceStep / 2);
        l.side = int8_t(bytes[i + 3]);
        for (size_t k = 0; k < l.like.size(); ++k) l.like[k] = int8_t(bytes[i + 4 + qsizetype(k)]);
        out.push_back(l);
    }
    return out;
}

// What the person said about who speaks: start, end and 1 or 2, over and over.
std::vector<Speech> marksOf(const Section& s) {
    const QVariantList all = s.settings.value("speech.marks").toList();
    std::vector<Speech> out;
    for (qsizetype i = 0; i + 2 < all.size(); i += 3) out.push_back({all[i].toDouble(), all[i + 1].toDouble(), all[i + 2].toInt() == 2 ? 1 : 0});
    return out;
}
QVariantList listOf(const std::vector<Speech>& marks) {
    QVariantList out;
    for (const Speech& m : marks) out << m.start << m.end << m.who + 1;
    return out;
}

QString placeOf(int person) { return person == 2 ? QStringLiteral("speech.speaker2") : QStringLiteral("speech.speaker"); }

QVariantMap usualView(bool back) {
    return {{"yaw", back ? 180.0 : 0.0}, {"pitch", 0.0}, {"roll", 0.0}, {"fov", CameraPose{}.fov}, {"wide", 0.0}, {"body", QVariantList{0.0, back ? -1.0 : 1.0, 0.0}}};
}
QVariantMap forwards() { return usualView(false); }
bool isUsual(const QVariantMap& m, bool back) {
    const auto of = [&](const char* name) { return m[name].toDouble(); };
    return std::abs(std::remainder(of("yaw") - (back ? 180 : 0), 360.0)) < 0.5 && std::abs(of("pitch")) < 0.5 && std::abs(of("roll")) < 0.5 && of("wide") == 0 &&
           std::abs(of("fov") - CameraPose{}.fov) < 0.5;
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
    m_folder = std::filesystem::path(qEnvironmentVariable("E360_TRACKER_DIR", QCoreApplication::applicationDirPath() + "/tracker").toStdU16String());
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

// The window asks for this many times after each change, so the last answers are kept.
const Conversation& VoiceSwitch::talkOf(const Section& s) {
    struct Known {
        QString heard, voices;
        QVariantList marks;
        double sensitivity;
        Conversation talk;
    };
    static std::list<Known> known;
    const bool two = s.settings.value("speech.two").toBool();
    const QString heard = s.settings.value("speech.heard").toString(), voices = two ? s.settings.value("speech.voices").toString() : QString();
    const QVariantList marks = two ? s.settings.value("speech.marks").toList() : QVariantList();
    const double sensitivity = settingsOf(s)["sensitivity"].toDouble();
    const auto it = std::find_if(known.begin(), known.end(), [&](const Known& k) {
        return k.sensitivity == sensitivity && k.heard == heard && k.voices == voices && k.marks == marks;
    });
    if (it != known.end()) {
        known.splice(known.begin(), known, it);
        return known.front().talk;
    }
    const Heard sure = unpack(heard);
    Conversation talk{speechIn(sure, sensitivity)};
    if (two) talk = tellApart(talk.speech, sure, unpackVoices(voices), marksOf(s));
    known.push_front({heard, voices, marks, sensitivity, std::move(talk)});
    if (known.size() > 40) known.pop_back();
    return known.front().talk;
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
                               {"section", section}, {"who", s.settings.value("speech.two").toBool() ? w.who + 1 : 0}, {"time", (w.start + w.end) / 2}, {"off", isOff(s, w)}, {"mine", section == m_project->sectionIndex()}};
        }
    };
    if (m_project->previewing()) add(m_project->here(), -1, 0, m_player->duration());
    else
        for (int i = 0; i < m_project->sectionCount(); ++i) {
            const Section& s = m_project->state().sections[size_t(i)];
            if (i >= m_project->mainCount() && i != m_project->sectionIndex()) continue;  // they would lie over those of the main track
            add(s, i, s.trimStart, m_project->endOfSection(i));
        }
    return out;
}

QVariantList VoiceSwitch::people() const {
    const Section& s = m_project->here();
    std::array<int, 2> count{};
    for (const Speech& w : speechOf(s)) count[size_t(w.who)] += w.end > m_project->trimStart() && w.start < m_project->trimEnd() && !isOff(s, w);
    QVariantList out;
    for (int person = 1; person <= 2; ++person) {
        const QVariantMap m = s.settings.value(placeOf(person)).toMap();
        out << QVariantMap{{"placed", !m.isEmpty()}, {"where", m.isEmpty() ? QString() : inWords(m)}, {"tracked", m.contains("path")}, {"count", count[size_t(person - 1)]}};
    }
    return out;
}

bool VoiceSwitch::alike() const { return two() && told() && talkOf(m_project->here()).alike > kSameVoice; }

bool VoiceSwitch::complete() const {
    const Section& s = m_project->here();
    return heard() && s.settings.contains(placeOf(1)) && (!two() || s.settings.contains(placeOf(2)));
}

void VoiceSwitch::setTwo(bool on) {
    if (on == two()) return;
    set("two", on);
    if (on) tellVoices();
}

bool VoiceSwitch::has(bool back) const {
    const QVariantList all = othersOf(m_project->here());
    return std::any_of(all.begin(), all.end(), [&](const QVariant& v) { return isUsual(v.toMap(), back); });
}

void VoiceSwitch::show(bool back, bool on) {
    if (on == has(back)) return;
    QVariantList all = othersOf(m_project->here());
    if (on) all.insert(back ? qsizetype(forwards()) : 0, usualView(back));
    else all.removeIf([&](const QVariant& v) { return isUsual(v.toMap(), back); });
    if (all.isEmpty()) emit changed();  // one view always stays
    else set("others", all);
}

QVariantList VoiceSwitch::ownOthers() const {
    QVariantList out;
    const QVariantList all = othersOf(m_project->here());
    for (qsizetype i = 0; i < all.size(); ++i)
        if (const QVariantMap m = all[i].toMap(); !isUsual(m, false) && !isUsual(m, true)) out << QVariantMap{{"name", inWords(m)}, {"index", i}};
    return out;
}

QStringList VoiceSwitch::others() const {
    QStringList out;
    for (const QVariant& v : othersOf(m_project->here())) out << inWords(v.toMap());
    return out;
}

void VoiceSwitch::start(std::function<void()> work) {
    if (m_thread.joinable()) m_thread.join();
    m_cancel = false;
    m_running = true;
    m_progress = 0;
    say({}, false);
    emit progressChanged();
    m_thread = std::thread(std::move(work));
}

void VoiceSwitch::onProgress(double done) {
    QMetaObject::invokeMethod(this, [this, done] {
        m_progress = done;
        emit progressChanged();
    }, Qt::QueuedConnection);
}

void VoiceSwitch::listen() {
    if (m_running || !m_player->loaded() || m_player->loading()) return;
    const QString clip = m_project->here().clip;
    if (m_known.contains(clip)) return set("heard", m_known[clip]);
    start([this, clip] {
        QFile file(":/speech/silero_vad_16k.onnx");
        const QByteArray model = file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
        std::string error;
        auto heard = findSpeech(std::filesystem::path(clip.toStdU16String()), {model.constData(), size_t(model.size())}, m_cancel, [this](double done) { onProgress(done); }, error);
        QMetaObject::invokeMethod(this, [this, clip, heard = std::move(heard), error] { onListened(clip, heard, error); }, Qt::QueuedConnection);
    });
}

void VoiceSwitch::tellVoices() {
    if (m_running || !heard() || told()) return;
    const QString clip = m_project->here().clip;
    if (m_knownVoices.contains(clip)) return set("voices", m_knownVoices[clip]);
    // Everything that might be speech, so that the sensitivity can change later.
    const auto speech = speechIn(unpack(m_project->setting("speech.heard").toString()), 1);
    start([this, clip, speech] {
        std::string error;
        const auto looks = findVoices(std::filesystem::path(clip.toStdU16String()), speech, m_folder / "speakers.onnx", m_cancel, [this](double done) { onProgress(done); }, error);
        QMetaObject::invokeMethod(this, [this, clip, voices = looks ? std::optional(pack(*looks)) : std::nullopt, error] {
            m_thread.join();
            m_running = false;
            if (voices) {
                m_knownVoices[clip] = *voices;
                if (m_project->here().clip == clip && two()) set("voices", *voices);
            }
            say(QString::fromStdString(error), !error.empty());
        }, Qt::QueuedConnection);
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

void VoiceSwitch::place(int person, const QVariantMap& where) {
    if (person == 1 || person == 2) m_project->setSetting(placeOf(person), where);
}

void VoiceSwitch::personHere(int person) {
    if (const QVariantMap now = viewNow(); !now.isEmpty()) place(person, now);
}

void VoiceSwitch::personTracked(int person) {
    if (const auto& follow = m_project->here().follow) setPath(person, follow->path);
}

void VoiceSwitch::setPath(int person, std::shared_ptr<const SubjectPath> tracked) {
    QVariantMap now = viewNow();
    if (!tracked || tracked->points.empty() || now.isEmpty()) return;
    // Tracking again corrects the path from there on.
    const QVariantMap old = m_project->setting(placeOf(person)).toMap();
    QVariantList path;
    const QVariantList known = old["path"].toList();
    double last = -1;
    for (qsizetype i = 0; i + 3 < known.size() && known[i].toDouble() < tracked->points.front().time; i += 4) {
        path << known[i] << known[i + 1] << known[i + 2] << known[i + 3];
        last = known[i].toDouble();
    }
    if (!known.isEmpty()) now["fov"] = old["fov"];
    for (const auto& p : tracked->points) {
        if (p.time < last + 0.2) continue;  // often enough; the way between is filled in
        last = p.time;
        path << p.time;
        for (double v : p.direction) path << std::round(v * 1e4) / 1e4;
    }
    now["path"] = path;
    place(person, now);
}

void VoiceSwitch::zoomHere(int person) {
    const QVariantMap now = viewNow();
    QVariantMap where = m_project->setting(placeOf(person)).toMap();
    if (now.isEmpty() || where.isEmpty()) return;
    where["fov"] = now["fov"];
    place(person, where);
}

void VoiceSwitch::give(double time, int person) {
    const Section& s = m_project->here();
    if (!two() || (person != 1 && person != 2)) return;
    const std::vector<Speech> speech = speechOf(s);
    for (const Speech& w : speech) {
        if (time < w.start || time >= w.end) continue;
        std::vector<Speech> marks = marksOf(s);
        std::erase_if(marks, [&](const Speech& m) { return std::min(m.end, w.end) - std::max(m.start, w.start) > 0.05; });
        marks.push_back({w.start, w.end, person - 1});
        QVariantList off;
        for (const QVariant& t : s.settings.value("speech.off").toList())
            if (t.toDouble() < w.start || t.toDouble() >= w.end) off << t;
        return m_project->setSettings({{"speech.marks", listOf(marks)}, {"speech.off", off}});
    }
}

// Whoever was taken for the one is the other.
void VoiceSwitch::swapVoices() {
    const Section& s = m_project->here();
    if (!two()) return;
    std::vector<Speech> marks = marksOf(s);
    if (marks.empty()) {
        // The longest stretch of each serves as the example.
        for (int who = 0; who < 2; ++who) {
            const Speech* longest = nullptr;
            for (const Speech& w : speechOf(s))
                if (w.who == who && (!longest || w.end - w.start > longest->end - longest->start)) longest = &w;
            if (longest) marks.push_back(*longest);
        }
    }
    for (Speech& m : marks) m.who = 1 - m.who;
    set("marks", listOf(marks));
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

// People ride along with the camera, or were tracked from it.
std::optional<Aim> VoiceSwitch::personOf(const Section& s, int person) {
    const QVariantMap who = s.settings.value(placeOf(person)).toMap();
    return who.isEmpty() ? std::nullopt : std::optional(aimOf(who, true));
}

std::optional<Aim> VoiceSwitch::speakerOf(const Section& s, double from, double to) {
    std::array<double, 2> spoken{};
    for (const Speech& w : speechOf(s)) spoken[size_t(w.who)] += std::max(0.0, std::min(to, w.end) - std::max(from, w.start));
    return personOf(s, spoken[1] > spoken[0] ? 2 : 1);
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
    if (const auto first = personOf(s, 1)) p.speakers.push_back(*first);
    if (const auto second = personOf(s, 2); second && two() && !p.speakers.empty()) p.speakers.push_back(*second);
    for (const Speech& w : speechOf(s))
        if (!isOff(s, w) && (w.who == 0 || p.speakers.size() > 1)) p.speech.push_back(w);
    // Other views are steadied like any other, and so stay with the way the camera travels, except where stabilisation
    // keeps facing one way.
    for (const QVariant& v : othersOf(s)) p.views.push_back(aimOf(v.toMap(), s.stabilize.lockDirection));
    return p;
}

void VoiceSwitch::make() {
    const Section& s = m_project->here();
    const Plan p = plan();
    if (!ready() || !complete()) return;
    const double frame = m_player->fps() > 0 ? 1 / m_player->fps() : 1.0 / 30, start = m_project->trimStart(), end = m_project->trimEnd();
    const auto shots = planShots(p.speech, start, end, int(p.views.size()), p.how);
    CameraTrack track = directShots(shots, std::max(start, end - frame), frame, p.speakers, p.views, p.how, m_player->stabilizer().get(), s.stabilize);
    for (const Keyframe& k : s.track.keys)
        if (k.time < start - frame / 2 || k.time > end - frame / 2) track.insert(k);
    const int turns = int(std::count_if(shots.begin(), shots.end(), [](const Shot& x) { return x.onSpeaker(); }));
    const int second = int(std::count_if(shots.begin(), shots.end(), [](const Shot& x) { return x.view == Shot::kSpeaker - 1; }));
    const int keys = int(track.keys.size());
    {
        const QScopedValueRollback guard(m_making, true);
        m_project->setTrack(std::move(track));
    }
    say(turns > 0 && two() ? tr("Done. Turns to person 1: %1, to person 2: %2. Keyframes: %3.").arg(turns - second).arg(second).arg(keys)
        : turns == 0 ? tr("Nobody speaks in this part, so the view never turns.")
        : turns == 1 ? tr("Done. The view turns to the speaker once, with %1 keyframes.").arg(keys)
                     : tr("Done. The view turns to the speaker %1 times, with %2 keyframes.").arg(turns).arg(keys), false);
}

}  // namespace e360
