#include "app/Session.h"

#include "media/PhotoFile.h"
#include "slow/ExtraFrames.h"
#include "thumbnail/PictureItem.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QQmlContext>
#include <QQuickWindow>
#include <rhi/qrhi.h>
#include <algorithm>
#include <cmath>
#include <utility>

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
    const double noise = settings.value("clean.picture").toDouble();
    s.noise = noise > 0 ? std::min(noise, 1.0) : 0;
    return s;
}

const QString kSphere = "360";  // the exporter's name for a whole panorama, beside the picture shapes

// These run round the edge of a picture, or away from its middle, and a panorama has neither.
EffectSettings onSphere(EffectSettings s) {
    for (Effect e : {Effect::Blur, Effect::SoftEdges, Effect::Glow, Effect::Vignette, Effect::Fringe}) s.amount[size_t(e)] = 0;
    return s;
}

// How much of a frame's time the shutter is open.
double shutterOf(const QVariantMap& settings) { return std::clamp(settings.value("motionBlur").toDouble(), 0.0, 1.0); }

}  // namespace

Framing framingOf(const QVariantMap& settings, const QString& shape) {
    const auto value = [&](const char* name, double fallback, double low, double high) {
        bool ok = false;
        const double v = settings.value("frame." + shape + '.' + name).toDouble(&ok);
        return ok && std::isfinite(v) ? std::clamp(v, low, high) : fallback;
    };
    return {value("pan", 0, -90, 90), value("tilt", 0, -60, 60), value("zoom", 1, 0.5, 3), settings.value("frame." + shape + ".fill").toBool(),
            value("x", 0, -1, 1), value("y", 0, -1, 1)};
}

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
    connect(&gps, &GpsOverlay::changed, this, &Session::showTitles);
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
    // Light copies are made when nothing else wants the graphics card.
    const auto share = [this] { light.setBusy(player.playing() || momentViewer.playing() || exporter.running() || photos.running() || tracker.running() || reframe.running() || travel.running() || highlights.running() || wordEdit.looking() || sceneSearch.running()); };
    connect(&player, &Player::playingChanged, this, share);
    connect(&exporter, &Exporter::runningChanged, this, share);
    connect(&photos, &PhotoExporter::runningChanged, this, share);
    connect(&tracker, &Tracker::trackedPerson, &voice, &VoiceSwitch::setPath);
    connect(&tracker, &Tracker::stateChanged, this, share);
    connect(&reframe, &AutoReframe::changed, this, share);
    connect(&travel, &TravelView::changed, this, share);
    connect(&highlights, &Highlights::changed, this, share);
    connect(&momentViewer, &MomentViewer::changed, this, share);
    connect(&wordEdit, &WordEdit::changed, this, share);
    connect(&sceneSearch, &SceneSearch::changed, this, share);
    connect(&tracker, &Tracker::stateChanged, this, &Session::showLensAndEffects);
    exporter.setParts([this](const QString& shape) { return parts(shape); });
    exporter.setHandoff([this](const ExportSettings& base, const QString& folder) { return handoff(base, folder); });
    exporter.setOverlays([this](const QString& shape) { return overlays(shape); });
    photos.setPhotos([this](bool onlyCurrent, bool onlySpheres) { return photoParts(onlyCurrent, onlySpheres); });
    thumbnail.setFraming([](const QVariantMap& settings) { return framingOf(settings, "16:9"); });
    thumbnail.setPart([this](int section, double pop) { return stillPart(project.job(section), pop); });
    momentViewer.setPart([this](const Section& s, std::shared_ptr<const Stabilizer> motion) { return part(project.jobOf(s, std::move(motion)), project.shape()); });
    wordEdit.setPart([this](int media) { return clipPart(media); });
    sceneSearch.setPart([this](int media) { return clipPart(media); });
    writer.setPart([this](int section) { return stillPart(project.job(section)); });
    wordEdit.setMoments([this] { return highlights.moments(); });
    // The model comes with the tracker's files.
    const QString models = qEnvironmentVariable("E360_TRACKER_DIR", QCoreApplication::applicationDirPath() + "/tracker");
    setVoiceModel(std::filesystem::path((models + "/voice.onnx").toStdU16String()));
    connect(&settings, &AppSettings::changed, this, &Session::useSettings);
    useSettings();
    describe();
}

ExportPart Session::clipPart(int media) {
    SectionJob job{project.state().media[size_t(media)]};
    job.filmed = project.facts(job.section.clip).filmed;
    job.stabilizer = player.stabilizerFor(std::filesystem::path(job.section.clip.toStdU16String()));
    return stillPart(std::move(job));
}

ExportPart Session::stillPart(SectionJob job, double pop) {
    job.section.settings.remove("extraFrames");  // a still has no use for them
    return part(std::move(job), "16:9", pop);
}

void Session::useSettings() {
    StabilizeSettings stabilize;
    stabilize.steady = settings.steady();
    stabilize.level = settings.level();
    project.setFresh({settings.shape(), settings.lines(), settings.fps()}, stabilize);
    project.setFolder(settings.wanted("projects"));
    voiceOver.setFolder(settings.folder("voice"));
    exporter.setFolder(settings.wanted("videos"));
    player.setLimits(settings.playMemory(), settings.keepOpen());
    // What can also be chosen elsewhere only changes when it was changed here.
    const bool first = !std::exchange(m_used.begun, true);
    if (std::exchange(m_used.format, settings.format()) != settings.format()) exporter.setFormat(settings.format());
    if (std::exchange(m_used.quality, settings.quality()) != settings.quality()) exporter.setQuality(settings.quality());
    if (const QString photosIn = settings.folder("photos"); std::exchange(m_used.photos, photosIn) != photosIn) photos.setFolder(QUrl::fromLocalFile(photosIn));
    if (const QString videosIn = settings.wanted("videos"); std::exchange(m_used.videos, videosIn) != videosIn && !first) publish.setPlace({});
    if (const int graphics = settings.graphics(); std::exchange(m_used.graphics, graphics) != graphics) {
        const bool ai = graphics == AppSettings::Everything, before = ClipReader::cardIsAllowed(), decode = graphics != AppSettings::AsLittleAsPossible;
        tracker.useProcessor(!ai);
        reframe.useProcessor(!ai);
        highlights.useProcessor(!ai);
        ClipReader::allowCard(decode);
        if (before != decode) player.readAgain();
    }
}

void Session::keepJournal(const QString& folder, const QString& about) {
    journal.start(folder, about);
    connect(&player, &Player::clipChanged, this, [this] {
        if (player.loading()) return;
        if (!player.error().isEmpty()) Journal::note("Can't open a clip: " + player.error());
        else if (player.loaded()) Journal::note(QString("Shows %1 (%2)").arg(player.title(), player.details().join("; ")));
    });
    connect(&project, &Project::fileUsed, this, [](const QString& file) { Journal::note("Project " + file); });
    connect(&project, &Project::failed, this, [](const QString& why) { Journal::note("Said: " + why); });
    connect(&exporter, &Exporter::runningChanged, this, [this] {
        if (exporter.running()) Journal::note("Exports");
    });
    connect(&exporter, &Exporter::finished, this, [this](bool ok) { Journal::note(ok ? "Export done. " + exporter.warning() : "Export ended: " + exporter.error()); });
    connect(&player, &Player::viewChanged, this, [this] {
        const QQuickWindow* window = player.view() ? player.view()->window() : nullptr;
        if (window) connect(window, &QQuickWindow::sceneGraphInitialized, this, [window] {
            if (const QRhi* rhi = window->rhi()) Journal::note(QString("Draws with %1 (%2)").arg(QString::fromUtf8(rhi->driverInfo().deviceName), QString::fromLatin1(rhi->backendName())));
        }, Qt::DirectConnection);  // on the thread that draws
    });
}

void Session::give(QQmlContext* context) {
    qmlRegisterType<PictureItem>("E360", 1, 0, "PictureItem");
    context->setContextProperty("thumbnail", &thumbnail);
    context->setContextProperty("player", &player);
    context->setContextProperty("journal", &journal);
    context->setContextProperty("steps", &steps);
    context->setContextProperty("appSettings", &settings);
    context->setContextProperty("machine", &machine);
    context->setContextProperty("project", &project);
    context->setContextProperty("shelf", &shelf);
    context->setContextProperty("exporter", &exporter);
    context->setContextProperty("photos", &photos);
    context->setContextProperty("recent", &recent);
    context->setContextProperty("recovery", &recovery);
    context->setContextProperty("gps", &gps);
    context->setContextProperty("tracker", &tracker);
    context->setContextProperty("voice", &voice);
    context->setContextProperty("reframe", &reframe);
    context->setContextProperty("highlights", &highlights);
    context->setContextProperty("momentViewer", &momentViewer);
    context->setContextProperty("rhythm", &rhythm);
    context->setContextProperty("travel", &travel);
    context->setContextProperty("colors", &colors);
    context->setContextProperty("shadow", &shadow);
    context->setContextProperty("transcript", &transcript);
    context->setContextProperty("publish", &publish);
    context->setContextProperty("youtube", &youtube);
    context->setContextProperty("uploader", &uploader);
    context->setContextProperty("light", &light);
    context->setContextProperty("ai", &ai);
    context->setContextProperty("wordEdit", &wordEdit);
    context->setContextProperty("sceneSearch", &sceneSearch);
    context->setContextProperty("writer", &writer);
    context->setContextProperty("voiceOver", &voiceOver);
}

void Session::describe() {
    const QString name = project.name().isEmpty() ? QFileInfo(project.suggestedFile().path()).completeBaseName() : project.name();
    const auto& sections = project.state().sections;
    const bool sphere = std::any_of(sections.begin(), sections.end(), [&](const Section& s) { return project.facts(s.clip).is360; });
    const auto& shots = project.shots();
    const auto gap = std::find_if(shots.begin(), shots.end(), [](const Showing& s) { return isEmpty(s.section); });
    exporter.setSubject({project.timelineLength(), project.mainFps(), project.shape(), name, project.timelineReady(), project.lines(), project.fps(), sphere, int(shots.size()), project.unreadableClip(),
                         gap == shots.end() ? -1 : gap->start});
    PhotoExporter::Subject p;
    p.aspect = project.aspect();
    for (const Section& m : project.state().media) {
        const std::filesystem::path file(m.clip.toStdU16String());
        if (!isPhotoFile(file)) continue;
        const ClipFacts& facts = project.facts(m.clip);
        p.ready = p.ready && facts.known;
        const bool round = facts.is360 || !facts.error.isEmpty();  // one that can't be read is tried, so that the person hears why
        ++p.all;
        p.spheres += round;
        if (project.previewing() && m.clip == project.here().clip) {
            p.current = QFileInfo(m.clip).fileName();
            p.currentSphere = round;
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
        // The tracker keeps its subject in the middle, where the window draws the marker.
        view->setFraming(tracker.running() ? Framing{} : framingOf(project.here().settings, project.shape()));
    }
}

void Session::showTitles() {
    SphereView* view = player.view();
    if (!view) return;
    if (!m_titles || m_titlesVersion != project.settingsVersion()) {
        m_titlesVersion = project.settingsVersion();
        if (auto all = lettering(project.aspect()); !m_titles || m_titles->titles() != all) m_titles = std::make_shared<TitleSet>(std::move(all));
    }
    const size_t captions = m_titles->titles().size() - project.state().titles.size();
    const int solid = player.playing() || project.title() < 0 ? -1 : int(captions) + project.title();
    std::vector<Overlay> all;
    if (!project.previewing()) {
        all = gps.set()->at(project.now(), view->pixels());
        for (Overlay& t : m_titles->at(project.now(), view->pixels(), solid)) all.push_back(std::move(t));
    }
    view->setOverlays(std::move(all));
}

std::vector<Title> Session::lettering(double aspect) const {
    std::vector<Title> all = transcript.captionTitles(aspect);
    const auto titles = project.titlesShown();
    all.insert(all.end(), titles.begin(), titles.end());
    return all;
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
    if (m_beside.shot != neighbour || m_beside.version != project.settingsVersion()) {
        m_beside = {part(project.shotJob(neighbour), project.shape()), neighbour, project.settingsVersion()};
    }
    const ExportPart& p = m_beside.part;
    // Its own moment: the two meet at the cut.
    const Showing& on = project.shots()[size_t(project.shot())];
    const Pace pace(p.start, p.end, p.speed), own(on.section.trimStart, on.end, on.section.speed);
    const double now = own.watched(player.position());
    const double t = pace.clip(neighbour < project.shot() ? pace.watched(p.end) + now - on.section.trimStart : p.start + now - own.watched(on.end));
    const FrameSet& frames = player.beside()->frames;
    std::optional<Sweep> sweep;
    if (p.shutter > 0 && project.outputFps() > 0) {
        const double w = pace.watched(t), half = p.shutter / project.outputFps() / 2;
        sweep = p.sweep(t, pace.clip(w - half), pace.clip(w + half));
    }
    view->setMix(mix, {player.beside(), p.camera(t), p.stabilizer ? p.stabilizer->bodyFromView(frames.time, p.stabilize) : kNoRotation, p.join, p.look, p.effects, p.framing, shadowAt(p.shadows, p.shadowStrength, p.stabilizer.get(), frames.time), sweep});
}

ExportPart Session::part(SectionJob job, const QString& shape, double pop) {
    ExportPart p;
    p.clip = std::filesystem::path(job.section.clip.toStdU16String());  // always the original, whatever the preview plays
    p.reader.sphere.swapLenses = job.section.lensSwapped;
    p.camera = std::move(job.camera);
    p.sweep = std::move(job.sweep);
    p.shutter = shutterOf(job.section.settings);
    p.stabilizer = std::move(job.stabilizer);
    p.stabilize = job.section.stabilize;
    p.join = joinOf(job.section.settings);
    LookSettings look = colors.lookOf(job.section.settings, job.filmed);
    look.contrast = std::clamp(look.contrast + 0.4 * pop, -1.0, 1.0);
    look.saturation = std::clamp(look.saturation + 0.5 * pop, -1.0, 1.0);
    p.look = bakeLook(look);
    p.effects = effectsOf(job.section.settings);
    p.shadows = shadowMarksOf(job.section.settings);
    p.shadowStrength = shadowStrengthOf(job.section.settings);
    if (shape == kSphere) {
        // It faces the way the section's view begins, and stays so: a scene that turns by itself makes people in a headset ill.
        p.camera = [pan = p.camera(job.view).yaw](double) { return CameraPose{pan, 0, 0, 90, kWholeSphere}; };
        p.sweep = {};  // so there is no motion blur either
        p.effects = onSphere(p.effects);
    } else p.framing = framingOf(job.section.settings, shape);
    if (job.section.settings.value("extraFrames").toBool()) p.extraFrames = extraFrames();
    p.speed = job.section.speed;
    p.volume = project.volumeOf(job.section);
    p.clean = Project::cleaningOf(job.section);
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
        p.shadow = shadowAt(shadowMarksOf(m.settings), shadowStrengthOf(m.settings), nullptr, 0);
        out.push_back(std::move(p));
    }
    return out;
}

std::shared_ptr<MotionFinder> Session::extraFrames() {
    auto finder = m_extraFrames.lock();
    if (!finder) m_extraFrames = finder = std::make_shared<ExtraFrames>(std::filesystem::path((QCoreApplication::applicationDirPath() + "/tracker").toStdU16String()), settings.graphics() == AppSettings::Everything ? ExtraFrames::Device::Any : ExtraFrames::Device::Processor);
    return finder;
}

OverlaysAt Session::overlays(const QString& shape) const {
    // The captions break their lines to fit each shape.
    auto titles = lettering(shape == kSphere ? 16.0 / 9 : shapeAspect(shape));
    if (titles.empty() && project.state().gps.files.empty()) return {};
    const auto both = [gauges = gps.set()->copy()](const TitleSet& words, double seconds, QSize picture) {
        auto all = gauges->at(seconds, picture);
        for (Overlay& t : words.at(seconds, picture)) all.push_back(std::move(t));
        return all;
    };
    if (shape == kSphere)
        // On the same screen in front of the viewer that ordinary footage hangs on.
        return [both, set = std::make_shared<TitleSet>(titles)](double seconds, QSize picture) {
            const double wide = kScreenFov / 360, high = kScreenFov * 9 / 16 / 180;
            auto out = both(*set, seconds, {int(std::lround(picture.width() * wide)), int(std::lround(picture.height() * high))});
            for (Overlay& o : out) o.place = {0.5 + (o.place.x() - 0.5) * wide, 0.5 + (o.place.y() - 0.5) * high, o.place.width() * wide, o.place.height() * high};
            return out;
        };
    // Gauges keep inside by themselves. A title takes up another part of the width in another shape. One that was inside the picture stays inside.
    if (shape != project.shape())
        for (Title& t : titles) {
            const QRectF was = titleBox(t, project.aspect()), now = titleBox(t, shapeAspect(shape));
            const auto nudge = [](double low, double high, double wasLow, double wasHigh) {
                return high - low >= 1 ? 0.5 - (low + high) / 2 : low < 0 && wasLow >= 0 ? -low : high > 1 && wasHigh <= 1 ? 1 - high : 0;
            };
            t.x += nudge(now.left(), now.right(), was.left(), was.right());
            t.y += nudge(now.top(), now.bottom(), was.top(), was.bottom());
        }
    return [both, set = std::make_shared<TitleSet>(std::move(titles))](double seconds, QSize picture) { return both(*set, seconds, picture); };
}

std::vector<ExportPart> Session::parts(const QString& shape) {
    player.pause();
    std::vector<ExportPart> out;
    for (SectionJob& job : project.jobs()) out.push_back(part(std::move(job), shape));
    return out;
}

}  // namespace e360
