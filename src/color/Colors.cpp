#include "color/Colors.h"

#include "app/Player.h"
#include "project/Project.h"
#include "render/SphereWindow.h"

#include <QBuffer>
#include <QFileInfo>
#include <QImage>
#include <algorithm>
#include <cmath>

namespace e360 {
namespace {

constexpr const char* kAmounts[] = {"lutAmount", "matchAmount", "filterAmount"};

double fallback(const QString& name) {
    return std::any_of(std::begin(kAmounts), std::end(kAmounts), [&](const char* a) { return name == QLatin1String(a); }) ? 1 : 0;
}

QVariantList toList(const ColorStats& s) {
    QVariantList out;
    for (float v : s.luma) out << double(v);
    for (float v : s.neutral) out << double(v);
    out << double(s.colourful);
    for (float v : s.shows) out << double(v);
    return out;
}

bool fromList(const QVariantList& list, ColorStats& s) {
    // Up to version 0.9 it ended before `shows`.
    if (list.size() != 9 && list.size() != 9 + qsizetype(s.shows.size())) return false;
    std::vector<float> v(size_t(list.size()));
    for (size_t i = 0; i < v.size(); ++i) {
        v[i] = list[qsizetype(i)].toFloat();
        if (!std::isfinite(v[i]) || v[i] < 0 || v[i] > 20) return false;
    }
    std::copy(v.begin(), v.begin() + 5, s.luma.begin());
    std::copy(v.begin() + 5, v.begin() + 8, s.neutral.begin());
    s.colourful = v[8];
    std::copy(v.begin() + 9, v.end(), s.shows.begin());
    return true;
}

constexpr int kLookSize = 128;

void through(const Cube& cube, std::vector<uint8_t>& rgb) {
    for (size_t i = 0; i + 2 < rgb.size(); i += 3) {
        const Rgb c = cube.at({float(rgb[i]) / 255, float(rgb[i + 1]) / 255, float(rgb[i + 2]) / 255});
        for (size_t k = 0; k < 3; ++k) rgb[i + k] = uint8_t(std::clamp(c[k], 0.0f, 1.0f) * 255 + 0.5f);
    }
}

// What belongs to one clip and must not go to another with a grade.
bool ownKey(const QString& key) { return key == "color.match" || key == "color.matchAmount" || key == "color.profile" || key == "color.fromLog"; }

bool seeClip(const ClipInfo& clip, const FrameSet& frames, const Rotation& bodyFromWindow, double fov, std::vector<uint8_t>& rgb) {
    std::vector<uint8_t> one;
    if (!drawSmall(clip, frames, bodyFromWindow, fov, kLookSize, one)) return false;
    rgb.insert(rgb.end(), one.begin(), one.end());
    return true;
}

// The clip, or picture, that the first one should look like. A few moments of it, so that one odd frame can't decide.
bool seeFile(const QString& file, std::vector<uint8_t>& rgb, Filmed& filmed, QString& error) {
    if (QImage image(file); !image.isNull()) {
        image = image.scaled(256, 256, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_RGB888);
        for (int y = 0; y < image.height(); ++y) rgb.insert(rgb.end(), image.constScanLine(y), image.constScanLine(y) + image.width() * 3);
        return true;
    }
    std::string why;
    auto reader = ClipReader::open(std::filesystem::path(file.toStdU16String()), {}, why);
    if (!reader) {
        error = QString::fromStdString(why);
        return false;
    }
    const ClipInfo& info = reader->info();
    filmed = info.filmed;
    for (double part : {0.1, 0.3, 0.5, 0.7, 0.9}) {
        if (!reader->seek(part * info.duration, false)) continue;
        if (const auto f = reader->next()) seeClip(info, *f, kNoRotation, 100, rgb);
    }
    if (rgb.empty()) error = Colors::tr("No pictures could be read from this file.");
    return !rgb.empty();
}

// Moments of a clip, and where the camera looks in them.
struct Glimpses {
    QString clip;
    ReaderOptions options;
    bool special = false;  // not normal colour, which its preview file may be
    struct Stretch {
        CameraFunction camera;
        std::shared_ptr<const Stabilizer> stabilizer;  // may be null
        StabilizeSettings stabilize;
        double start = 0, end = 0;
    };
    std::vector<Stretch> stretches;
    LookSettings look;  // its colours up to here count
};
constexpr int kMoments = 6;

ColorStats seeGlimpses(const Glimpses& g, const std::atomic<bool>& stop, QString& error) {
    std::string why;
    const auto path = std::filesystem::path(g.clip.toStdU16String());
    std::unique_ptr<ClipReader> reader;
    // The small preview file shows the same and is far quicker to read.
    if (const auto proxy = g.special ? std::nullopt : findProxy(path)) reader = ClipReader::open(*proxy, g.options, why);
    if (!reader) reader = ClipReader::open(path, g.options, why);
    if (!reader) {
        error = QString::fromStdString(why);
        return {};
    }
    const ClipInfo& info = reader->info();
    double whole = 0;
    const auto length = [&](const Glimpses::Stretch& s) { return std::max(0.0, (s.end > 0 ? std::min(s.end, info.duration) : info.duration) - s.start); };
    for (const auto& s : g.stretches) whole += length(s);
    std::vector<uint8_t> rgb;
    for (int i = 0; i < kMoments && !stop; ++i) {
        // Spread evenly over everything that is used.
        double at = (i + 0.5) / kMoments * whole;
        for (const auto& s : g.stretches) {
            if (at > length(s)) {
                at -= length(s);
                continue;
            }
            const double t = s.start + at;
            if (!reader->seek(t, false)) break;
            const auto frames = reader->next();
            if (!frames) break;
            const CameraPose pose = s.camera(t);
            const Rotation body = s.stabilizer ? s.stabilizer->bodyFromView(frames->time, s.stabilize) : kNoRotation;
            seeClip(info, *frames, compose(body, poseMatrix(pose)), std::clamp(pose.fov, 60.0, 110.0), rgb);
            break;
        }
    }
    if (rgb.empty()) {
        if (!stop) error = Colors::tr("No pictures could be read from this file.");
        return {};
    }
    if (const auto cube = bakeLook(g.look)) through(*cube, rgb);
    return measureColor(rgb);
}

void makeNormal(std::vector<uint8_t>& rgb, const Filmed& filmed) {
    LookSettings look;
    look.filmed = filmed;
    if (filmed.profile != ColorProfile::Normal) through(*bakeLook(look), rgb);
}

}  // namespace

Colors::Colors(Player* player, Project* project, QObject* parent) : QObject(parent), m_player(player), m_project(project) {
    m_pool.setMaxThreadCount(1);
    connect(project, &Project::changed, this, &Colors::update);
    connect(player, &Player::viewChanged, this, &Colors::showOnView);
    connect(player, &Player::clipShown, this, &Colors::showOnView);
    connect(player, &Player::clipChanged, this, [this] {
        // An answer about another clip is no use.
        if (m_player->loading() && m_matching) {
            ++m_job;
            m_matching = false;
            emit matchChanged();
        }
        update();
    });
    update();
}

Colors::~Colors() {
    stopEvening();
    m_pool.waitForDone();
}

QVariantList Colors::filters() const {
    QVariantList out;
    for (const Filter& f : e360::filters()) out << QVariantMap{{"id", f.id}, {"name", tr(f.name)}};
    return out;
}

QVariant Colors::value(const QString& name) const {
    if (name == "filter") return m_project->setting("color.filter", "");
    return m_project->setting("color." + name, fallback(name));
}

void Colors::set(const QString& name, const QVariant& value) { m_project->setSetting("color." + name, value); }

void Colors::reset() { m_project->clearSettings("color."); }

QString Colors::lut() const { return QFileInfo(m_project->setting("color.lut").toString()).completeBaseName(); }
void Colors::chooseLut(const QUrl& file) {
    QString error;
    const auto cube = loadCube(file.toLocalFile(), error);
    m_luts[file.toLocalFile()] = {cube, error};
    if (!cube) {
        m_lutProblem = error;
        emit changed();
        return;
    }
    m_project->setSetting("color.lut", file.toLocalFile());
}
void Colors::clearLut() {
    m_lutProblem.clear();
    if (m_project->setting("color.lut").toString().isEmpty()) emit changed();
    m_project->setSetting("color.lut", "");
}

QVariantList Colors::profiles() const {
    QVariantList out;
    for (const ProfileName& p : e360::profiles()) out << QVariantMap{{"id", p.id}, {"name", tr(p.name)}};
    return out;
}
QString Colors::profile() const {
    for (const ProfileName& p : e360::profiles())
        if (p.profile == m_look.filmed.profile) return p.id;
    return {};
}
void Colors::setProfile(const QString& id) {
    // The whole clip was filmed the same way. A match was worked out from the colours it had until now.
    m_project->editSettings({}, [&, clip = m_project->here().clip](const Section& s, QVariantMap& settings) {
        if (s.clip != clip) return;
        for (const char* old : {"color.fromLog", "color.match", "color.matchAmount"}) settings.remove(old);
        settings["color.profile"] = id;
    });
}
bool Colors::profileFound() const { return m_player->clip() && m_player->clip()->filmed.profile != ColorProfile::Normal; }

QString Colors::matchedTo() const { return m_project->setting("color.match").toMap()["name"].toString(); }
void Colors::clearMatch() { m_project->setSetting("color.match", QVariantMap()); }

void Colors::matchTo(const QUrl& url) {
    const SphereView* view = m_player->view();
    if (!view || !view->shown() || !m_player->loaded() || m_player->loading()) return;
    m_player->pause();
    m_matching = true;
    m_matchProblem.clear();
    emit matchChanged();
    const Rotation camera = compose(view->bodyFromView(), poseMatrix(view->framedPose()));
    m_pool.start([this, job = ++m_job, shown = view->shown(), camera, fov = view->framedPose().fov, file = url.toLocalFile(), filmed = m_look.filmed] {
        std::vector<uint8_t> mine, other;
        QString error;
        Filmed otherFilmed;
        if (!seeClip(*shown->clip, shown->frames, camera, fov, mine)) error = tr("This clip's picture could not be read.");
        else if (seeFile(file, other, otherFilmed, error)) {
            makeNormal(mine, filmed);
            makeNormal(other, otherFilmed);
        }
        QMetaObject::invokeMethod(this, [this, job, error, name = QFileInfo(file).fileName(), from = measureColor(mine), to = measureColor(other)] {
            if (job != m_job) return;
            m_matching = false;
            m_matchProblem = error;
            if (error.isEmpty()) m_project->setSetting("color.match", QVariantMap{{"name", name}, {"from", toList(from)}, {"to", toList(to)}});
            emit matchChanged();
        }, Qt::QueuedConnection);
    });
}

// ---- Evening out the clips of a project

int Colors::clipCount() const { return m_project->mediaCount(); }

const Section& Colors::chosen(int clip) const {
    const ProjectState& s = m_project->state();
    const Section& own = s.media[size_t(clip)];
    for (const Section& one : s.sections)
        if (one.clip == own.clip) return one;
    return own;
}

int Colors::reference() const {
    const auto& media = m_project->state().media;
    for (size_t i = 0; i < media.size(); ++i)
        if (media[i].clip == m_reference) return int(i);
    // Until one is chosen: the one the others already follow, or else the first.
    for (int i = 0; i < clipCount(); ++i)
        if (const QString to = chosen(i).settings.value("color.match").toMap()["name"].toString(); !to.isEmpty())
            for (size_t k = 0; k < media.size(); ++k)
                if (QFileInfo(media[k].clip).fileName() == to) return int(k);
    return 0;
}

void Colors::setReference(int clip) {
    if (clip < 0 || clip >= clipCount() || m_evening) return;
    m_reference = m_project->state().media[size_t(clip)].clip;
    emit clipsChanged();
}

bool Colors::ofProject(const QVariantMap& settings) const {
    const QString to = settings.value("color.match").toMap()["name"].toString();
    const auto& media = m_project->state().media;
    return !to.isEmpty() && std::any_of(media.begin(), media.end(), [&](const Section& m) { return QFileInfo(m.clip).fileName() == to; });
}

bool Colors::referenceGraded() const {
    if (clipCount() == 0) return false;
    LookSettings look = const_cast<Colors*>(this)->lookOf(chosen(reference()).settings, {});
    look.filmed = {};
    look.match.reset();
    look.matchAmount = 1;
    if (!look.lut) look.lutAmount = 1;
    if (look.filter.empty()) look.filterAmount = 1;
    return !(look == LookSettings{});
}

QVariantList Colors::clips() const {
    QVariantList out;
    for (int i = 0; i < clipCount(); ++i) {
        const Section& s = chosen(i);
        const ClipFacts& facts = m_project->facts(s.clip);
        const LookSettings look = const_cast<Colors*>(this)->lookOf(s.settings, facts.filmed);
        Small& small = m_small[s.clip];
        if (small.plain != facts.picture || !(small.look == look)) {
            small = {facts.picture, facts.picture, look};
            const auto cube = bakeLook(look);
            QImage image;
            if (cube && image.loadFromData(QByteArray::fromBase64(facts.picture.section(',', 1).toLatin1()))) {
                image = image.convertToFormat(QImage::Format_RGB888);
                for (int y = 0; y < image.height(); ++y) {
                    uchar* row = image.scanLine(y);
                    std::vector<uint8_t> rgb(row, row + image.width() * 3);
                    through(*cube, rgb);
                    std::copy(rgb.begin(), rgb.end(), row);
                }
                QByteArray png;
                QBuffer buffer(&png);
                if (buffer.open(QIODevice::WriteOnly) && image.save(&buffer, "PNG")) small.picture = "data:image/png;base64," + QString::fromLatin1(png.toBase64());
            }
        }
        const auto unread = m_unread.find(s.clip);
        out << QVariantMap{{"name", QFileInfo(s.clip).fileName()}, {"picture", small.picture},
                           {"matchedTo", look.match ? s.settings.value("color.match").toMap()["name"] : QVariant("")},
                           {"strength", look.matchAmount},
                           {"problem", !facts.error.isEmpty() ? facts.error : unread != m_unread.end() ? unread->second : QString()}};
    }
    return out;
}

void Colors::evenOut(bool grade) {
    if (m_evening || clipCount() < 2) return;
    m_player->pause();
    const int first = reference();
    m_reference = m_project->state().media[size_t(first)].clip;
    std::vector<Glimpses> todo;
    const std::vector<SectionJob> jobs = m_project->jobs();
    for (int i = 0; i < clipCount(); ++i) {
        const Section& own = m_project->state().media[size_t(i)];
        const ClipFacts& facts = m_project->facts(own.clip);
        Glimpses g;
        g.clip = own.clip;
        g.options.hardware = false;
        const Section& s = chosen(i);
        g.options.sphere.swapLenses = s.lensSwapped;
        const LookSettings look = lookOf(s.settings, facts.filmed);
        g.special = facts.filmed.profile != ColorProfile::Normal || look.filmed.profile != ColorProfile::Normal;
        g.look.filmed = look.filmed;
        // The others should look like the reference does now. But if it followed one of them until now, it leads as it was filmed.
        if (i == first && !ofProject(s.settings)) {
            g.look.match = look.match;
            g.look.matchAmount = look.matchAmount;
        }
        for (const SectionJob& j : jobs)
            if (j.section.clip == own.clip) g.stretches.push_back({j.camera, j.stabilizer, j.section.stabilize, j.section.trimStart, j.section.trimEnd});
        if (g.stretches.empty())
            g.stretches.push_back({[track = own.track](double t) { return track.at(t); }, nullptr, {}, own.trimStart, own.trimEnd});
        // The reference first: without it there is nothing to do.
        todo.insert(i == first ? todo.begin() : todo.end(), std::move(g));
    }
    m_evening = true;
    m_evened = 0;
    m_unread.clear();
    m_stop = std::make_shared<std::atomic<bool>>(false);
    emit clipsChanged();
    m_pool.start([this, todo = std::move(todo), stop = m_stop, grade] {
        std::map<QString, ColorStats> seen;
        std::map<QString, QString> unread;
        for (const Glimpses& g : todo) {
            QString error;
            const ColorStats stats = seeGlimpses(g, *stop, error);
            if (*stop) return;
            if (error.isEmpty()) seen[g.clip] = stats;
            else unread[g.clip] = error;
            const bool lost = &g == &todo.front() && !error.isEmpty();
            QMetaObject::invokeMethod(this, [this, stop] {
                if (*stop) return;
                ++m_evened;
                emit clipsChanged();
            }, Qt::QueuedConnection);
            if (lost) break;
        }
        QMetaObject::invokeMethod(this, [this, stop, grade, seen, unread, reference = todo.front().clip]() mutable {
            if (*stop) return;
            std::optional<ColorStats> to;
            if (const auto it = seen.find(reference); it != seen.end()) {
                to = it->second;
                seen.erase(it);
            }
            m_unread = unread;
            m_evening = false;
            finishEvening(seen, to, reference, grade);
            emit clipsChanged();
        }, Qt::QueuedConnection);
    });
}

void Colors::finishEvening(const std::map<QString, ColorStats>& from, const std::optional<ColorStats>& to, const QString& reference, bool grade) {
    const auto& media = m_project->state().media;
    const auto lead = std::find_if(media.begin(), media.end(), [&](const Section& m) { return m.clip == reference; });
    if (!to || lead == media.end()) return;  // another project may be open by now
    const QVariantMap model = chosen(int(lead - media.begin())).settings;
    const QString name = QFileInfo(reference).fileName();
    m_project->editSettings({}, [&](const Section& s, QVariantMap& settings) {
        if (s.clip == reference) {
            if (ofProject(settings)) settings.remove("color.match"), settings.remove("color.matchAmount");
            return;
        }
        const auto mine = from.find(s.clip);
        if (mine == from.end()) return;
        // One that was matched before keeps the strength that was chosen for it.
        if (settings.value("color.match").toMap().isEmpty()) settings.remove("color.matchAmount");
        settings["color.match"] = QVariantMap{{"name", name}, {"from", toList(mine->second)}, {"to", toList(*to)}};
        if (!grade) return;
        settings.removeIf([](const auto& i) { return i.key().startsWith("color.") && !ownKey(i.key()); });
        for (auto i = model.begin(); i != model.end(); ++i)
            if (i.key().startsWith("color.") && !ownKey(i.key())) settings[i.key()] = i.value();
    });
}

void Colors::stopEvening() {
    if (!m_evening) return;
    *m_stop = true;
    m_evening = false;
    emit clipsChanged();
}

void Colors::setStrength(int clip, double strength) {
    if (clip < 0 || clip >= clipCount()) return;
    const QString path = m_project->state().media[size_t(clip)].clip;
    m_project->editSettings("match strength " + path, [&](const Section& s, QVariantMap& settings) {
        if (s.clip == path) settings["color.matchAmount"] = std::clamp(strength, 0.0, 1.0);
    });
}

void Colors::removeMatch(int clip) {
    if (clip < 0 || clip >= clipCount()) return;
    const QString path = m_project->state().media[size_t(clip)].clip;
    m_project->editSettings({}, [&](const Section& s, QVariantMap& settings) {
        if (s.clip == path) settings.remove("color.match"), settings.remove("color.matchAmount");
    });
}

void Colors::removeAllMatches() {
    m_project->editSettings({}, [&](const Section&, QVariantMap& settings) {
        if (ofProject(settings)) settings.remove("color.match"), settings.remove("color.matchAmount");
    });
}

const Colors::Lut& Colors::lutFor(const QString& file) {
    const auto [it, fresh] = m_luts.try_emplace(file);
    if (fresh && !file.isEmpty()) it->second.cube = loadCube(file, it->second.problem);
    return it->second;
}

LookSettings Colors::lookOf(const QVariantMap& settings, const Filmed& filmed) {
    LookSettings s;
    const auto number = [&](const char* name, double low) {
        return std::clamp(settings.value(QStringLiteral("color.") + name, fallback(name)).toDouble(), low, low < -1 ? -low : 1.0);
    };
    s.exposure = number("exposure", -3);
    s.contrast = number("contrast", -1);
    s.highlights = number("highlights", -1);
    s.shadows = number("shadows", -1);
    s.temperature = number("temperature", -1);
    s.tint = number("tint", -1);
    s.saturation = number("saturation", -1);
    s.lutAmount = number("lutAmount", 0);
    s.matchAmount = number("matchAmount", 0);
    s.filterAmount = number("filterAmount", 0);
    s.filter = settings.value("color.filter").toString().toStdString();
    // The file says how it was filmed, until the person says otherwise.
    ColorProfile profile = filmed.profile;
    // Projects from version 0.4 only know D-Log M.
    if (const QVariant old = settings.value("color.fromLog"); old.isValid()) profile = old.toBool() ? ColorProfile::DLogM : ColorProfile::Normal;
    const QString chosen = settings.value("color.profile").toString();
    for (const ProfileName& p : e360::profiles())
        if (chosen == QLatin1String(p.id)) profile = p.profile;
    if (profile != ColorProfile::Normal) s.filmed = {profile, filmed.fullRange};
    const QVariantMap match = settings.value("color.match").toMap();
    if (LookSettings::Match m; fromList(match["from"].toList(), m.from) && fromList(match["to"].toList(), m.to)) s.match = m;
    s.lut = lutFor(settings.value("color.lut").toString()).cube;
    return s;
}

void Colors::update() {
    const auto clip = m_player->clip();
    const LookSettings s = lookOf(m_project->here().settings, clip ? clip->filmed : Filmed{});
    if (const QString file = m_project->setting("color.lut").toString(); file != m_lutFile) {
        m_lutFile = file;
        m_lutProblem = lutFor(file).problem;
    }
    if (!(s == m_look)) {
        m_look = s;
        m_cube = bakeLook(s);
        showOnView();
    }
    ++m_version;
    emit changed();
    emit clipsChanged();
}

void Colors::showOnView() {
    SphereView* view = m_player->view();
    // The clip before keeps its own look until the new one has a picture.
    if (view && !(view->shown() && view->shown()->clip != m_player->clip())) view->setLook(m_cube);
}

}  // namespace e360
