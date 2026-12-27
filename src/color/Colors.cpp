#include "color/Colors.h"

#include "app/Player.h"
#include "project/Project.h"
#include "render/SphereWindow.h"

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
    return out << double(s.colourful);
}

bool fromList(const QVariantList& list, ColorStats& s) {
    if (list.size() != 9) return false;
    float v[9];
    for (int i = 0; i < 9; ++i) {
        v[i] = list[i].toFloat();
        if (!std::isfinite(v[i]) || v[i] < 0 || v[i] > 20) return false;
    }
    std::copy(v, v + 5, s.luma.begin());
    std::copy(v + 5, v + 8, s.neutral.begin());
    s.colourful = v[8];
    return true;
}

constexpr int kLookSize = 128;

bool seeClip(const ClipInfo& clip, const FrameSet& frames, const Rotation& bodyFromWindow, double fov, std::vector<uint8_t>& rgb) {
    std::vector<uint8_t> one;
    if (!drawSmall(clip, frames, bodyFromWindow, fov, kLookSize, one)) return false;
    rgb.insert(rgb.end(), one.begin(), one.end());
    return true;
}

// The clip, or picture, that the first one should look like. A few moments of it, so that one odd frame can't decide.
bool seeFile(const QString& file, std::vector<uint8_t>& rgb, bool& log, QString& error) {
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
    log = info.sphere && info.sphere->filmedInLog;
    for (double part : {0.1, 0.3, 0.5, 0.7, 0.9}) {
        if (!reader->seek(part * info.duration, false)) continue;
        if (const auto f = reader->next()) seeClip(info, *f, kNoRotation, 100, rgb);
    }
    if (rgb.empty()) error = Colors::tr("No pictures could be read from this file.");
    return !rgb.empty();
}

void takeOutLog(std::vector<uint8_t>& rgb) {
    const auto cube = dlogmCube();
    for (size_t i = 0; i + 2 < rgb.size(); i += 3) {
        const Rgb c = cube->at({float(rgb[i]) / 255, float(rgb[i + 1]) / 255, float(rgb[i + 2]) / 255});
        for (size_t k = 0; k < 3; ++k) rgb[i + k] = uint8_t(std::clamp(c[k], 0.0f, 1.0f) * 255 + 0.5f);
    }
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

Colors::~Colors() { m_pool.waitForDone(); }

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

void Colors::setFromLog(bool on) { m_project->setSetting("color.fromLog", on); }

QString Colors::matchedTo() const { return m_project->setting("color.match").toMap()["name"].toString(); }
void Colors::clearMatch() { m_project->setSetting("color.match", QVariantMap()); }

void Colors::matchTo(const QUrl& url) {
    const SphereView* view = m_player->view();
    if (!view || !view->shown() || !m_player->loaded() || m_player->loading()) return;
    m_player->pause();
    m_matching = true;
    m_matchProblem.clear();
    emit matchChanged();
    const Rotation camera = compose(view->bodyFromView(), poseMatrix(view->pose()));
    m_pool.start([this, job = ++m_job, shown = view->shown(), camera, fov = view->pose().fov, file = url.toLocalFile(), log = fromLog()] {
        std::vector<uint8_t> mine, other;
        QString error;
        bool otherLog = false;
        if (!seeClip(*shown->clip, shown->frames, camera, fov, mine)) error = tr("This clip's picture could not be read.");
        else if (seeFile(file, other, otherLog, error)) {
            if (log) takeOutLog(mine);
            if (otherLog) takeOutLog(other);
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

const Colors::Lut& Colors::lutFor(const QString& file) {
    const auto [it, fresh] = m_luts.try_emplace(file);
    if (fresh && !file.isEmpty()) it->second.cube = loadCube(file, it->second.problem);
    return it->second;
}

LookSettings Colors::lookOf(const QVariantMap& settings, bool filmedInLog) {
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
    // The camera says whether it filmed in D-Log M, until the person says otherwise.
    s.fromLog = settings.value("color.fromLog", filmedInLog).toBool();
    const QVariantMap match = settings.value("color.match").toMap();
    if (LookSettings::Match m; fromList(match["from"].toList(), m.from) && fromList(match["to"].toList(), m.to)) s.match = m;
    s.lut = lutFor(settings.value("color.lut").toString()).cube;
    return s;
}

void Colors::update() {
    const auto clip = m_player->clip();
    const LookSettings s = lookOf(m_project->here().settings, clip && clip->sphere && clip->sphere->filmedInLog);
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
}

void Colors::showOnView() {
    SphereView* view = m_player->view();
    // The clip before keeps its own look until the new one has a picture.
    if (view && !(view->shown() && view->shown()->clip != m_player->clip())) view->setLook(m_cube);
}

}  // namespace e360
