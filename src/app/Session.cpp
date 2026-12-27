#include "app/Session.h"

#include "media/PhotoFile.h"
#include "slow/ExtraFrames.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QQmlContext>

namespace e360 {
namespace {

JoinSettings joinOf(const QVariantMap& settings) {
    return {settings.value("alignJoin", true).toBool(), settings.value("evenJoin", true).toBool()};
}

EffectSettings effectsOf(const QVariantMap& settings) {
    EffectSettings s;
    for (size_t i = 0; i < s.amount.size(); ++i) {
        const double v = settings.value(QStringLiteral("effect.") + kEffectNames[i]).toDouble();
        s.amount[i] = v > 0 ? std::min(v, 1.0) : 0;  // also when a file says something that isn't a number
    }
    return s;
}

// How much of a frame's time the shutter is open.
double shutterOf(const QVariantMap& settings) { return std::clamp(settings.value("motionBlur").toDouble(), 0.0, 1.0); }

}  // namespace

Session::Session() {
    connect(&project, &Project::changed, this, &Session::describe);
    connect(&player, &Player::stabilizeChanged, this, &Session::describe);
    connect(&project, &Project::fileUsed, &recent, &Recent::add);
    connect(&project, &Project::changed, this, &Session::showLensAndEffects);
    connect(&player, &Player::viewChanged, this, &Session::showLensAndEffects);
    connect(&player, &Player::clipShown, this, &Session::showLensAndEffects);
    connect(&player, &Player::presented, this, &Session::showMix);
    connect(&project, &Project::changed, this, [this] { if (player.settled()) showMix(); });
    for (auto signal : {&Project::changed, &Project::placeChanged}) connect(&project, signal, this, &Session::showTitles);
    connect(&player, &Player::presented, this, &Session::showTitles);
    connect(&player, &Player::positionChanged, this, &Session::showBlur);
    connect(&project, &Project::changed, this, &Session::showBlur);
    connect(&player, &Player::playingChanged, this, &Session::showTitles);
    connect(&player, &Player::viewChanged, this, [this] {
        if (SphereView* view = player.view())
            for (auto signal : {&QQuickItem::widthChanged, &QQuickItem::heightChanged}) connect(view, signal, this, &Session::showTitles);
        if (SphereView* view = player.view()) connect(view, &SphereView::poseChanged, this, &Session::showBlur);
    });
    connect(&project, &Project::changed, this, [this] { player.setMusic(project.soundBed()); });
    exporter.setMusic([this](std::string& warning) {
        if (const QStringList bad = project.unreadableMusic(); !bad.isEmpty())
            warning = tr("Missing from the export, because it could not be read: %1.").arg(bad.join(", ")).toStdString();
        return project.soundBed();
    });
    exporter.setParts([this] { return parts(); });
    exporter.setOverlays([this]() -> OverlaysAt {
        if (project.state().titles.empty()) return {};
        return [titles = std::make_shared<TitleSet>(project.state().titles)](double seconds, QSize picture) { return titles->at(seconds, picture); };
    });
    photos.setPhotos([this](bool onlyCurrent, bool onlySpheres) { return photoParts(onlyCurrent, onlySpheres); });
    describe();
}

void Session::give(QQmlContext* context) {
    context->setContextProperty("player", &player);
    context->setContextProperty("project", &project);
    context->setContextProperty("exporter", &exporter);
    context->setContextProperty("photos", &photos);
    context->setContextProperty("recent", &recent);
    context->setContextProperty("recovery", &recovery);
    context->setContextProperty("tracker", &tracker);
    context->setContextProperty("voice", &voice);
    context->setContextProperty("reframe", &reframe);
    context->setContextProperty("travel", &travel);
    context->setContextProperty("colors", &colors);
}

void Session::describe() {
    const QString name = project.name().isEmpty() ? QFileInfo(project.suggestedFile().path()).completeBaseName() : project.name();
    exporter.setSubject({project.timelineLength(), project.mainFps(), project.shape(), name, project.timelineReady(), project.lines(), project.fps()});
    PhotoExporter::Subject p;
    p.aspect = project.aspect();
    for (const Section& m : project.state().media) {
        const std::filesystem::path file(m.clip.toStdU16String());
        if (!isPhotoFile(file)) continue;
        const ClipFacts& facts = project.facts(m.clip);
        p.ready = p.ready && facts.known;
        const bool sphere = facts.is360 || !facts.error.isEmpty();  // one that can't be read is tried, so that the person hears why
        ++p.all;
        p.spheres += sphere;
        if (project.previewing() && m.clip == project.here().clip) {
            p.current = QFileInfo(m.clip).fileName();
            p.currentSphere = sphere;
        }
    }
    photos.setSubject(p);
}

void Session::showLensAndEffects() {
    SphereView* view = player.view();
    // The clip before keeps its own until the new one has a picture.
    if (view && !(view->shown() && view->shown()->clip != player.clip())) {
        view->setJoin(joinOf(project.here().settings));
        view->setEffects(effectsOf(project.here().settings));
    }
}

void Session::showTitles() {
    SphereView* view = player.view();
    if (!view) return;
    const auto& titles = project.state().titles;
    if (!m_titles || m_titles->titles() != titles) m_titles = std::make_shared<TitleSet>(titles);
    view->setOverlays(project.previewing() || titles.empty() ? std::vector<Overlay>{} : m_titles->at(project.now(), view->pixels(), player.playing() ? -1 : project.title()));
}

void Session::showBlur() {
    SphereView* view = player.view();
    if (!view || (view->shown() && view->shown()->clip != player.clip())) return;
    view->setSweep(project.sweepNow(shutterOf(project.here().settings)));
}

void Session::showMix() {
    SphereView* view = player.view();
    if (!view) return;
    int neighbour = -1;
    const Mix mix = project.mixNow(neighbour);
    if (neighbour < 0 || !player.beside()) return view->setMix(neighbour < 0 ? mix : Mix{}, {});
    if (m_beside.section != neighbour || m_beside.version != project.settingsVersion()) {
        m_beside = {part(project.job(neighbour)), neighbour, project.settingsVersion()};
    }
    const ExportPart& p = m_beside.part;
    // Its own moment: the two meet at the cut.
    const Pace pace(p.start, p.end, p.speed), own = project.pace();
    const double now = own.watched(player.position());
    const double t = pace.clip(neighbour < project.sectionIndex() ? pace.watched(p.end) + now - project.trimStart() : p.start + now - own.watched(project.trimEnd()));
    const FrameSet& frames = player.beside()->frames;
    std::optional<Sweep> sweep;
    if (p.shutter > 0 && project.outputFps() > 0) {
        const double w = pace.watched(t), half = p.shutter / project.outputFps() / 2;
        sweep = p.sweep(t, pace.clip(w - half), pace.clip(w + half));
    }
    view->setMix(mix, {player.beside(), p.camera(t), p.stabilizer ? p.stabilizer->bodyFromView(frames.time, p.stabilize) : kNoRotation, p.join, p.look, p.effects, sweep});
}

ExportPart Session::part(SectionJob job) {
    ExportPart p;
    p.clip = std::filesystem::path(job.section.clip.toStdU16String());  // never the small preview file
    p.reader.sphere.swapLenses = job.section.lensSwapped;
    p.camera = std::move(job.camera);
    p.sweep = std::move(job.sweep);
    p.shutter = shutterOf(job.section.settings);
    p.stabilizer = std::move(job.stabilizer);
    p.stabilize = job.section.stabilize;
    p.join = joinOf(job.section.settings);
    p.look = bakeLook(colors.lookOf(job.section.settings, job.filmed));
    p.effects = effectsOf(job.section.settings);
    if (job.section.settings.value("extraFrames").toBool()) p.extraFrames = extraFrames();
    p.speed = job.section.speed;
    p.volume = project.volumeOf(job.section);
    p.start = job.section.trimStart;
    p.end = job.section.trimEnd;
    p.in = job.in;
    p.out = job.out;
    return p;
}

std::vector<PhotoPart> Session::photoParts(bool onlyCurrent, bool onlySpheres) {
    player.pause();
    std::vector<PhotoPart> out;
    // Photos of one batch mostly share their colours, and a table takes a moment to make.
    std::optional<LookSettings> last;
    std::shared_ptr<const Cube> cube;
    for (const Section& m : project.state().media) {
        PhotoPart p;
        p.file = std::filesystem::path(m.clip.toStdU16String());
        const ClipFacts& facts = project.facts(m.clip);
        if (!isPhotoFile(p.file) || (onlySpheres && !facts.is360 && facts.error.isEmpty()) || (onlyCurrent && m.clip != project.here().clip)) continue;
        const LookSettings look = colors.lookOf(m.settings, facts.filmed);
        if (!last || !(*last == look)) cube = bakeLook(look);
        last = look;
        p.look = cube;
        p.pose = m.track.at(m.trimStart);
        p.effects = effectsOf(m.settings);
        out.push_back(std::move(p));
    }
    return out;
}

std::shared_ptr<MotionFinder> Session::extraFrames() {
    auto finder = m_extraFrames.lock();
    if (!finder) m_extraFrames = finder = std::make_shared<ExtraFrames>(std::filesystem::path((QCoreApplication::applicationDirPath() + "/tracker").toStdU16String()));
    return finder;
}

std::vector<ExportPart> Session::parts() {
    player.pause();
    std::vector<ExportPart> out;
    for (SectionJob& job : project.jobs()) out.push_back(part(std::move(job)));
    return out;
}

}  // namespace e360
