#include "highlights/Highlights.h"

#include "media/PhotoFile.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDataStream>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QImage>
#include <QSaveFile>
#include <algorithm>
#include <cmath>

namespace e360 {
namespace {

constexpr quint32 kMark = 0x33363048, kVersion = 2;  // one more whenever Scout finds something else
constexpr int kWide = 192, kHigh = 108;
constexpr const char* kReasons[kReasonCount] = {"bends", "company", "speech", "sound", "scenery"};

std::filesystem::path toPath(const QString& s) { return std::filesystem::path(s.toStdU16String()); }

// Another file under the same name must not get the old answer.
QString keepName(const QString& clip) {
    const QFileInfo f(clip);
    const QString about = clip + '|' + QString::number(f.size()) + '|' + QString::number(f.lastModified().toMSecsSinceEpoch());
    return QString::fromLatin1(QCryptographicHash::hash(about.toUtf8(), QCryptographicHash::Sha1).toHex()) + ".seen";
}

template <class T> void write(QDataStream& s, const std::vector<T>& list) {
    s << quint32(list.size());
    for (const T& v : list) s << v;
}
template <class T> void read(QDataStream& s, std::vector<T>& list) {
    quint32 count = 0;
    s >> count;
    list.clear();
    for (quint32 i = 0; i < count && s.status() == QDataStream::Ok; ++i) {
        T v{};
        s >> v;
        list.push_back(v);
    }
}

QString inWords(const Evidence& clip, const Moment& m) {
    switch (m.why) {
    case Reason::Bends: return Highlights::tr("A bend");
    case Reason::Speech: return Highlights::tr("Someone speaks");
    case Reason::Sound: return Highlights::tr("A sudden sound");
    case Reason::Scenery: return Highlights::tr("New scenery");
    case Reason::Company: break;
    }
    switch (m.company < 0 ? Kind::Person : clip.company[size_t(m.company)].kind) {
    case Kind::Rider: return Highlights::tr("A motorbike or bicycle");
    case Kind::Animal: return Highlights::tr("An animal");
    default: return Highlights::tr("People");
    }
}

QString drawPicture(ClipReader& reader, const Stabilizer* motion, double time, const std::optional<Direction>& body) {
    if (!reader.seek(time, false)) return {};
    const auto frames = reader.next();
    if (!frames) return {};
    const ClipInfo& clip = reader.info();
    std::vector<uint8_t> rgb;
    Rotation view = motion ? motion->bodyFromView(frames->time, {false, true, false, 0}) : kNoRotation;
    if (body) {
        const Direction d = unrotate(view, *body);
        const auto m = poseMatrix({std::atan2(d[0], d[1]) * 180 / M_PI, std::asin(std::clamp(d[2], -1.0, 1.0)) * 180 / M_PI});
        view = compose(view, {m[0], m[1], m[2], m[3], m[4], m[5], m[6], m[7], m[8]});
    }
    if (!drawSmall(clip, *frames, view, 90, kWide, rgb)) return {};
    QImage image(rgb.data(), kWide, kWide, kWide * 3, QImage::Format_RGB888);
    // An ordinary video comes squeezed into the square.
    image = clip.projection == Projection::Flat ? image.scaled(kWide, kHigh, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                                                : image.copy(0, (kWide - kHigh) / 2, kWide, kHigh);
    QByteArray bytes;
    QBuffer buffer(&bytes);
    if (!buffer.open(QIODevice::WriteOnly) || !image.save(&buffer, "PNG")) return {};
    return "data:image/png;base64," + QString::fromLatin1(bytes.toBase64());
}

}  // namespace

QByteArray packEvidence(const Evidence& e) {
    QByteArray bytes;
    QDataStream s(&bytes, QIODevice::WriteOnly);
    s.setVersion(QDataStream::Qt_6_8);
    s.setFloatingPointPrecision(QDataStream::SinglePrecision);
    s << kMark << kVersion << e.duration;
    write(s, e.turning), write(s, e.leaning), write(s, e.scenery), write(s, e.heard), write(s, e.loud);
    s << quint32(e.company.size());
    for (const Subject& c : e.company) {
        s << qint32(c.kind) << quint32(c.points.size());
        for (size_t i = 0; i < c.points.size(); ++i) {
            const auto& p = c.points[i];
            s << p.time << p.direction[0] << p.direction[1] << p.direction[2] << p.size << c.sure[i];
        }
    }
    s << kMark;  // so that half a file is noticed
    return bytes;
}

std::optional<Evidence> unpackEvidence(const QByteArray& bytes) {
    QDataStream s(bytes);
    s.setVersion(QDataStream::Qt_6_8);
    s.setFloatingPointPrecision(QDataStream::SinglePrecision);
    quint32 mark = 0, version = 0, count = 0;
    Evidence e;
    s >> mark >> version;
    if (mark != kMark || version != kVersion) return {};
    s >> e.duration;
    read(s, e.turning), read(s, e.leaning), read(s, e.scenery), read(s, e.heard), read(s, e.loud);
    s >> count;
    for (quint32 k = 0; k < count && s.status() == QDataStream::Ok; ++k) {
        qint32 kind = 0;
        quint32 points = 0;
        s >> kind >> points;
        Subject c;
        c.kind = Kind(std::clamp(int(kind), 0, kKindCount - 1));
        for (quint32 i = 0; i < points && s.status() == QDataStream::Ok; ++i) {
            SubjectPath::Point p;
            double sure = 0;
            s >> p.time >> p.direction[0] >> p.direction[1] >> p.direction[2] >> p.size >> sure;
            c.points.push_back(p);
            c.sure.push_back(sure);
        }
        if (c.points.empty()) return {};
        e.company.push_back(std::move(c));
    }
    mark = 0;
    s >> mark;
    if (s.status() != QDataStream::Ok || mark != kMark) return {};
    return e;
}

struct Highlights::Job {
    QString clip, keep;  // where the answer is kept, or empty
    SphereOptions sphere;
    std::optional<CameraModel> camera;
    double duration = 0;
};

Highlights::Highlights(Player* player, Project* project, QObject* parent) : QObject(parent), m_player(player), m_project(project) {
    m_models = std::filesystem::path((QCoreApplication::applicationDirPath() + "/tracker").toStdU16String());
    if (const auto other = qEnvironmentVariable("E360_TRACKER_DIR"); !other.isEmpty()) m_models = std::filesystem::path(other.toStdU16String());
    const MomentTaste usual;
    for (const char* r : kReasons) m_settings[r] = true;
    m_settings["turn"] = true;
    m_settings["all"] = true;
    m_settings["together"] = usual.together;
    m_settings["each"] = usual.each;
    m_painter.setMaxThreadCount(1);
    connect(project, &Project::changed, this, [this] {
        if (m_running) return;
        // Clips have come or gone, or the person looks at another one.
        if (const QStringList now = wanted(); now != m_scope && (!m_moments.empty() || !m_scope.isEmpty())) {
            m_message.clear();
            return pick();
        }
        emit changed();
    });
}

Highlights::~Highlights() {
    m_cancel = m_quit = true;
    if (m_thread.joinable()) m_thread.join();
    m_painter.clear();
    m_painter.waitForDone();
}

void Highlights::say(const QString& message, bool failed) {
    m_message = message;
    m_failed = failed;
    emit changed();
}

QStringList Highlights::wanted() const {
    QStringList out;
    const bool all = m_settings["all"].toBool();
    for (const Section& m : m_project->state().media)
        if (m_project->facts(m.clip).usable() && !isPhotoFile(std::filesystem::path(m.clip.toStdU16String())) && (all || m.clip == m_project->here().clip)) out << m.clip;
    return out;
}

bool Highlights::looked() const {
    const QStringList clips = wanted();
    return !clips.isEmpty() && std::all_of(clips.begin(), clips.end(), [&](const QString& c) { return m_known.contains(c); });
}

int Highlights::mediaOf(const QString& clip) const {
    const auto& media = m_project->state().media;
    const auto m = std::find_if(media.begin(), media.end(), [&](const Section& s) { return s.clip == clip; });
    return m == media.end() ? -1 : int(m - media.begin());
}

QVariantList Highlights::moments() const {
    QVariantList out;
    const auto used = [this](const Found& f) {
        const auto& sections = m_project->state().sections;
        return std::any_of(sections.begin(), sections.end(), [&](const Section& s) {
            // A long section that happens to run past it doesn't count, such as the whole clip.
            const double end = s.trimEnd < 0 ? m_project->facts(s.clip).duration : s.trimEnd, both = std::min(end, f.moment.end) - std::max(s.trimStart, f.moment.start);
            return s.clip == f.clip && both > std::max(end - s.trimStart, f.moment.end - f.moment.start) / 2;
        });
    };
    for (const Found& f : m_moments)
        out << QVariantMap{{"clip", f.clip}, {"media", mediaOf(f.clip)}, {"name", QFileInfo(f.clip).fileName()}, {"start", f.moment.start}, {"end", f.moment.end},
                           {"why", inWords(m_known.at(f.clip)->seen, f.moment)}, {"picture", m_pictures.value(f.picture)}, {"on", f.on}, {"used", used(f)}};
    return out;
}

int Highlights::chosen() const { return int(std::count_if(m_moments.begin(), m_moments.end(), [](const Found& f) { return f.on; })); }

double Highlights::seconds() const {
    double sum = 0;
    for (const Found& f : m_moments)
        if (f.on) sum += f.moment.end - f.moment.start;
    return sum;
}

void Highlights::set(const QString& name, const QVariant& value) {
    if (!m_settings.contains(name) || m_settings[name] == value) return;
    m_settings[name] = value;
    m_message.clear();
    if (!m_running && !m_scope.isEmpty()) pick();
    else emit changed();
}

void Highlights::toggle(int i) {
    if (i < 0 || i >= count()) return;
    m_moments[size_t(i)].on = !m_moments[size_t(i)].on;
    emit changed();
}

void Highlights::chooseAll(bool on) {
    for (Found& f : m_moments) f.on = on;
    emit changed();
}

void Highlights::find() {
    if (!ready()) return;
    if (looked()) return pick();
    if (m_thread.joinable()) m_thread.join();
    m_player->pause();
    std::vector<Job> jobs;
    for (const QString& clip : wanted()) {
        if (m_known.contains(clip)) continue;
        const ClipFacts& f = m_project->facts(clip);
        jobs.push_back({clip, m_folder.isEmpty() ? QString() : QDir(m_folder).filePath(keepName(clip)), {m_project->state().media[size_t(mediaOf(clip))].lensSwapped}, f.camera, std::max(1.0, f.duration)});
    }
    m_cancel = false;
    m_running = true;
    m_progress = 0;
    m_secondsLeft = -1;
    m_elapsed.start();
    say({}, false);
    emit progressChanged();
    m_thread = std::thread([this, jobs = std::move(jobs)] { work(jobs); });
}

void Highlights::stop() {
    if (m_running) m_cancel = true;
}

void Highlights::work(const std::vector<Job>& jobs) {
    QFile file(":/speech/silero_vad_16k.onnx");
    const QByteArray model = file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    double whole = 0, before = 0;
    for (const Job& j : jobs) whole += j.duration;
    QStringList problems;
    for (const Job& j : jobs) {
        if (m_cancel) break;
        auto known = std::make_shared<Known>();
        std::string error;
        if (j.camera) known->motion = Stabilizer::load(toPath(j.clip), *j.camera, error);  // some have no motion data, which is fine
        std::optional<Evidence> seen;
        if (QFile kept(j.keep); !j.keep.isEmpty() && kept.open(QIODevice::ReadOnly)) seen = unpackEvidence(kept.readAll());
        if (!seen) {
            error.clear();
            seen = scout({toPath(j.clip), m_models, {model.constData(), size_t(model.size())}, j.sphere, known->motion, m_forceProcessor}, m_finder, m_cancel, [&](double done) {
                QMetaObject::invokeMethod(this, [this, at = (before + done * j.duration) / whole] {
                    m_progress = std::clamp(at, 0.0, 1.0);
                    const double spent = double(m_elapsed.elapsed()) / 1000;
                    m_secondsLeft = spent > 5 && m_progress > 0.02 ? spent * (1 - m_progress) / m_progress : -1;
                    emit progressChanged();
                }, Qt::QueuedConnection);
            }, error);
            if (m_finder) QMetaObject::invokeMethod(this, [this, device = m_finder->device()] { m_device = device; emit changed(); }, Qt::QueuedConnection);
            if (!seen && !error.empty()) problems << QFileInfo(j.clip).fileName() + ": " + QString::fromStdString(error);
            if (seen && !j.keep.isEmpty() && QDir().mkpath(QFileInfo(j.keep).path())) {
                // If it can't be kept, it is looked for again next time.
                if (QSaveFile keep(j.keep); keep.open(QIODevice::WriteOnly)) keep.write(packEvidence(*seen)), keep.commit();
            }
        }
        before += j.duration;
        if (!seen) continue;
        known->seen = std::move(*seen);
        QMetaObject::invokeMethod(this, [this, clip = j.clip, known] { m_known[clip] = known; }, Qt::QueuedConnection);
    }
    QMetaObject::invokeMethod(this, [this, problems] {
        m_thread.join();
        m_running = false;
        m_message = problems.join('\n');
        m_failed = !problems.isEmpty();
        // Stopped half way, or one clip can't be read: the others still count.
        pick();
        emit finished();
    }, Qt::QueuedConnection);
}

void Highlights::pick() {
    m_scope = wanted();
    MomentTaste taste;
    for (int r = 0; r < kReasonCount; ++r) taste.on[size_t(r)] = m_settings[kReasons[r]].toBool();
    taste.together = m_settings["together"].toDouble();
    taste.each = m_settings["each"].toDouble();
    QStringList clips;
    std::vector<const Evidence*> seen;
    for (const QString& c : std::as_const(m_scope))
        if (const auto k = m_known.find(c); k != m_known.end()) clips << c, seen.push_back(&k->second->seen);
    std::vector<Found> before = std::move(m_moments);
    m_moments.clear();
    const bool all = !before.empty() && std::all_of(before.begin(), before.end(), [](const Found& b) { return b.on; });
    for (const Moment& m : pickMoments(seen, taste)) {
        Found f{clips[m.clip], m, {}, all};
        // What was chosen or left out stays so, also when a slider moves it a little.
        for (const Found& b : before)
            if (b.clip == f.clip && std::min(b.moment.end, m.end) - std::max(b.moment.start, m.start) > (m.end - m.start) / 2) f.on = b.on;
        m_moments.push_back(std::move(f));
    }
    if (m_moments.empty() && !seen.empty() && m_message.isEmpty()) {
        m_failed = false;
        m_message = tr("Nothing stood out. Tick more of what counts, or choose parts by hand.");
    }
    draw();
    emit changed();
}

std::optional<Aim> Highlights::aimOf(const Found& f) const {
    const int i = mediaOf(f.clip);
    if (i < 0 || !m_settings["turn"].toBool() || !m_project->facts(f.clip).is360) return {};
    const Section& media = m_project->state().media[size_t(i)];
    if (f.moment.why == Reason::Speech) return VoiceSwitch::speakerOf(media, f.moment.start, f.moment.end);
    if (f.moment.why != Reason::Company || f.moment.company < 0) return {};
    const Subject& s = m_known.at(f.clip)->seen.company[size_t(f.moment.company)];
    auto path = std::make_shared<SubjectPath>();
    path->points = s.points;
    path->end = s.end();
    std::vector<double> sizes;
    for (const auto& p : s.points)
        if (p.time > f.moment.start - 3 && p.time < f.moment.end + 3) sizes.push_back(p.size);
    if (sizes.empty()) sizes.push_back(20);
    std::nth_element(sizes.begin(), sizes.begin() + ptrdiff_t(sizes.size() / 2), sizes.end());
    Aim aim;
    aim.pose.fov = std::clamp(sizes[sizes.size() / 2] * 3, 55.0, 95.0);
    aim.path = std::move(path);
    aim.onCamera = true;
    return aim;
}

std::optional<CameraTrack> Highlights::trackOf(const Found& f) const {
    const auto aim = aimOf(f);
    if (!aim) return {};
    const Section& media = m_project->state().media[size_t(mediaOf(f.clip))];
    // Moves that the person made themselves are worth more than ours.
    const auto theirs = [&](const Keyframe& k) { return k.time >= f.moment.start && k.time < f.moment.end; };
    if (media.follow || std::any_of(media.track.keys.begin(), media.track.keys.end(), theirs)) return {};
    const double fps = m_project->facts(f.clip).fps, frame = fps > 0 ? 1 / fps : 1.0 / 30;
    TurnSettings cut;
    cut.turn = 0;
    return directShots({{0, f.moment.start}}, std::max(f.moment.start, f.moment.end - frame), frame, {}, {*aim}, cut, m_known.at(f.clip)->motion.get(), media.stabilize);
}

void Highlights::draw() {
    struct Picture { QString name; double time; std::optional<Direction> body; };
    std::map<QString, std::vector<Picture>> missing;
    for (Found& f : m_moments) {
        Picture p;
        p.time = (f.moment.start + f.moment.end) / 2;
        if (const auto aim = aimOf(f)) {
            p.body = aim->body;
            if (aim->path)
                p.body = std::min_element(aim->path->points.begin(), aim->path->points.end(), [&](const auto& a, const auto& b) { return std::abs(a.time - p.time) < std::abs(b.time - p.time); })->direction;
        }
        p.name = f.clip + '|' + QString::number(p.time, 'f', 1);
        if (p.body) p.name += QString("|%1|%2").arg((*p.body)[0], 0, 'f', 1).arg((*p.body)[1], 0, 'f', 1);
        f.picture = p.name;
        if (m_pictures.contains(p.name) || m_drawing.contains(p.name)) continue;
        m_drawing << p.name;
        missing[f.clip].push_back(std::move(p));
    }
    for (auto& [clip, pictures] : missing) {
        ReaderOptions options;
        options.hardware = false;  // the graphics card has better things to do
        options.sphere.swapLenses = m_project->state().media[size_t(mediaOf(clip))].lensSwapped;
        m_painter.start([this, clip, pictures, options, motion = m_known.at(clip)->motion] {
            std::string unused;
            std::unique_ptr<ClipReader> reader;
            if (const auto small = findProxy(toPath(clip))) reader = ClipReader::open(*small, options, unused);
            if (!reader) reader = ClipReader::open(toPath(clip), options, unused);
            for (const Picture& p : pictures) {
                if (m_quit) return;
                const QString drawn = reader ? drawPicture(*reader, motion.get(), p.time, p.body) : QString();
                QMetaObject::invokeMethod(this, [this, name = p.name, drawn] {
                    m_pictures[name] = drawn;
                    m_drawing.remove(name);
                    emit changed();
                }, Qt::QueuedConnection);
            }
        });
    }
}

void Highlights::show(int i) {
    if (i < 0 || i >= count()) return;
    const Found f = m_moments[size_t(i)];  // going there may choose them anew
    const int media = mediaOf(f.clip);
    if (media < 0) return;
    m_project->lookAt(media);
    m_project->markPart(media, f.moment.start, f.moment.end);
}

std::optional<Section> Highlights::sectionOf(int i) const {
    if (i < 0 || i >= count()) return {};
    const Found& f = m_moments[size_t(i)];
    return m_project->sectionFor({mediaOf(f.clip), f.moment.start, f.moment.end, trackOf(f)});
}

std::shared_ptr<const Stabilizer> Highlights::motionOf(const QString& clip) const {
    const auto k = m_known.find(clip);
    return k == m_known.end() ? nullptr : k->second->motion;
}

void Highlights::add() {
    std::vector<ClipPart> parts;
    for (const Found& f : m_moments)
        if (const int media = mediaOf(f.clip); f.on && media >= 0) parts.push_back({media, f.moment.start, f.moment.end, trackOf(f)});
    if (parts.empty()) return;
    for (Found& f : m_moments) f.on = false;  // so that the next ones don't bring these along again
    m_project->backToTimeline(m_project->addParts(parts));
}

}  // namespace e360
