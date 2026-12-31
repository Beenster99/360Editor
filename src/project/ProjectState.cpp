#include "project/ProjectState.h"

#include "media/PhotoFile.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <algorithm>
#include <cmath>

namespace e360 {
namespace {

// 2 added the followed subject, 3 several clips, 4 empty space between them, 5 tracks and more transitions than a dissolve and a wipe. A project is
// written as the lowest that holds it, so that older versions can open what they understand.
constexpr int kFormat = 5;
constexpr double kLongestBlend = 10;
constexpr const char* kEaseNames[kEaseCount] = {"smooth", "linear", "easeIn", "easeOut", "hold", "curve"};

QString tr(const char* text) { return QCoreApplication::translate("Project", text); }

QJsonObject writePose(const CameraPose& p) {
    return {{"yaw", p.yaw}, {"pitch", p.pitch}, {"roll", p.roll}, {"fov", p.fov}, {"wide", p.wide}};
}

CameraPose readPose(const QJsonObject& o) {
    CameraPose p;
    p.yaw = o["yaw"].toDouble();
    p.pitch = std::clamp(o["pitch"].toDouble(), -90.0, 90.0);
    p.roll = o["roll"].toDouble();
    p.wide = std::clamp(o["wide"].toDouble(), 0.0, 2.0);
    p.fov = std::clamp(o["fov"].toDouble(90), 1.0, maxFov(p.wide));
    return p;
}

// The path is long, so it is kept as rows of numbers: time, direction, size.
QJsonObject writeFollow(const Follow& f) {
    QJsonArray path;
    const auto digits = [](double v, double scale) { return std::round(v * scale) / scale; };
    for (const auto& p : f.path->points)
        path.append(QJsonArray{digits(p.time, 1e6), digits(p.direction[0], 1e6), digits(p.direction[1], 1e6),
                               digits(p.direction[2], 1e6), digits(p.size, 1e3)});
    return {{"pan", f.pan}, {"tilt", f.tilt}, {"calm", f.calm}, {"end", f.path->end}, {"path", path}};
}

std::optional<Follow> readFollow(const QJsonObject& o) {
    auto path = std::make_shared<SubjectPath>();
    for (const auto& v : o["path"].toArray()) {
        const QJsonArray a = v.toArray();
        SubjectPath::Point p{a[0].toDouble(-1), {a[1].toDouble(), a[2].toDouble(), a[3].toDouble()}, a[4].toDouble()};
        const double length = std::hypot(p.direction[0], p.direction[1], p.direction[2]);
        if (p.time < 0 || std::abs(length - 1) > 0.01 || (!path->points.empty() && p.time <= path->points.back().time)) continue;
        path->points.push_back(p);
    }
    if (path->points.empty()) return {};
    path->end = std::max(o["end"].toDouble(), path->points.back().time);
    Follow f;
    f.path = std::move(path);
    f.pan = std::clamp(o["pan"].toDouble(), -180.0, 180.0);
    f.tilt = std::clamp(o["tilt"].toDouble(), -90.0, 90.0);
    f.calm = std::clamp(o["calm"].toDouble(f.calm), 0.0, 1.0);
    return f;
}

QJsonObject writeFile(const QString& file, const QDir& folder) { return {{"path", file}, {"relative", folder.relativeFilePath(file)}}; }

// Where the file is now: where it was, or in the same place beside the project, or right beside it.
QString readFile(const QJsonObject& o, const QDir& folder) {
    const QString path = o["path"].toString(), relative = o["relative"].toString();
    if (QFileInfo::exists(path)) return path;
    for (const QString& c : {relative, QFileInfo(relative).fileName()})
        if (!c.isEmpty() && QFileInfo(folder, c).isFile()) return QDir::cleanPath(folder.absoluteFilePath(c));
    return path;
}

QJsonObject writeSection(const Section& s, const QDir& folder) {
    QJsonArray keys;
    for (const Keyframe& k : s.track.keys) {
        QJsonObject o = writePose(k.pose);
        o["time"] = k.time;
        o["ease"] = kEaseNames[int(k.ease)];
        if (k.ease == Ease::Curve) o["curve"] = QJsonArray{k.curve[0], k.curve[1], k.curve[2], k.curve[3]};
        keys.append(o);
    }
    QJsonObject trim{{"start", s.trimStart}};
    if (s.trimEnd >= 0) trim["end"] = s.trimEnd;
    QJsonObject o{
        {"clip", writeFile(s.clip, folder)},
        {"lensSwapped", s.lensSwapped},
        {"trim", trim},
        {"camera", QJsonObject{{"still", writePose(s.track.still)}, {"keyframes", keys}}},
        {"stabilise", QJsonObject{{"steady", s.stabilize.steady}, {"level", s.stabilize.level},
                                  {"lockDirection", s.stabilize.lockDirection}, {"smoothness", s.stabilize.smoothness}}},
        {"settings", QJsonObject::fromVariantMap(s.settings)}};
    if (!s.speed.plain()) o["speed"] = QJsonObject{{"start", s.speed.start}, {"end", s.speed.end}};
    if (s.follow) o["follow"] = writeFollow(*s.follow);
    if (s.entrance != Blend::None) o["entrance"] = QJsonObject{{"kind", kBlendNames[int(s.entrance)]}, {"seconds", s.entranceSeconds}};
    return o;
}

Section readSection(const QJsonObject& o, const QDir& folder) {
    Section s;
    s.clip = readFile(o["clip"].toObject(), folder);
    s.lensSwapped = o["lensSwapped"].toBool();
    s.trimStart = std::max(0.0, o["trim"]["start"].toDouble());
    s.trimEnd = o["trim"]["end"].toDouble(-1);
    if (s.trimEnd <= s.trimStart) s.trimEnd = -1;
    s.speed = {std::clamp(o["speed"]["start"].toDouble(1), kSlowest, kFastest), std::clamp(o["speed"]["end"].toDouble(1), kSlowest, kFastest)};
    const QJsonObject camera = o["camera"].toObject();
    s.track.still = readPose(camera["still"].toObject());
    for (const auto& v : camera["keyframes"].toArray()) {
        const QJsonObject k = v.toObject();
        if (!k["time"].isDouble() || k["time"].toDouble() < 0) continue;
        Keyframe key{k["time"].toDouble(), readPose(k), Ease::Smooth};
        for (int e = 0; e < kEaseCount; ++e)
            if (k["ease"].toString() == QLatin1String(kEaseNames[e])) key.ease = Ease(e);
        if (const QJsonArray c = k["curve"].toArray(); key.ease == Ease::Curve && c.size() == 4)
            key.curve = tidy({c[0].toDouble(), c[1].toDouble(), c[2].toDouble(), c[3].toDouble()});
        s.track.insert(key);
    }
    if (o["follow"].isObject()) s.follow = readFollow(o["follow"].toObject());
    const QJsonObject st = o["stabilise"].toObject();
    s.stabilize.steady = st["steady"].toBool(s.stabilize.steady);
    s.stabilize.level = st["level"].toBool(s.stabilize.level);
    s.stabilize.lockDirection = st["lockDirection"].toBool(s.stabilize.lockDirection);
    s.stabilize.smoothness = std::clamp(st["smoothness"].toDouble(s.stabilize.smoothness), 0.0, 1.0);
    s.settings = o["settings"].toObject().toVariantMap();
    const QJsonObject entrance = o["entrance"].toObject();
    for (int b = 0; b < kBlendCount; ++b)
        if (entrance["kind"].toString() == QLatin1String(kBlendNames[b])) s.entrance = Blend(b);
    s.entranceSeconds = std::clamp(entrance["seconds"].toDouble(s.entranceSeconds), 0.0, kLongestBlend);
    return s;
}

constexpr const char* kTrackNames[kTrackKindCount] = {"video", "photo", "text", "audio"};

QJsonArray writeTracks(const std::vector<Track>& tracks) {
    QJsonArray out;
    for (const Track& t : tracks) out.append(QJsonObject{{"id", t.id}, {"kind", kTrackNames[int(t.kind)]}, {"number", t.number}, {"hidden", t.hidden}, {"locked", t.locked}});
    return out;
}

std::vector<Track> readTracks(const QJsonArray& a) {
    std::vector<Track> out;
    for (const auto& v : a) {
        const QJsonObject o = v.toObject();
        Track t{o["id"].toInt(), TrackKind::Video, std::max(1, o["number"].toInt(1)), o["hidden"].toBool(), o["locked"].toBool()};
        const auto kind = std::find(std::begin(kTrackNames), std::end(kTrackNames), o["kind"].toString());
        if (t.id < 1 || kind == std::end(kTrackNames) || trackOf(out, t.id)) continue;
        t.kind = TrackKind(kind - std::begin(kTrackNames));
        if (t.id == kMainTrack) t.kind = TrackKind::Video;
        out.push_back(t);
    }
    std::stable_partition(out.begin(), out.end(), [](const Track& t) { return t.kind != TrackKind::Audio; });
    if (!trackOf(out, kMainTrack)) out.insert(std::find_if(out.begin(), out.end(), [](const Track& t) { return t.kind == TrackKind::Audio; }), Track{kMainTrack});
    return out;
}

// The track that something says it is on, if there is such a one for its kind, or else the first or a new one.
int trackFor(ProjectState& s, TrackKind kind, const QJsonValue& id) {
    if (const Track* t = trackOf(s.tracks, id.toInt()); t && t->kind == kind) return t->id;
    for (const Track& t : s.tracks)
        if (t.kind == kind) return t.id;
    return addTrack(s.tracks, kind);
}

QJsonObject writeMusic(const Music& m, const QDir& folder) {
    QJsonObject o{{"file", writeFile(m.file, folder)}, {"start", m.start}, {"from", m.from}, {"volume", m.volume}, {"fadeIn", m.fadeIn}, {"fadeOut", m.fadeOut}};
    if (m.seconds >= 0) o["seconds"] = m.seconds;
    if (!m.label.isEmpty()) o["label"] = m.label;
    if (m.link) {
        o["link"] = m.link;
        if (!m.speed.plain()) o["speed"] = QJsonObject{{"start", m.speed.start}, {"end", m.speed.end}, {"from", m.paceFrom}, {"to", m.paceTo}};
        if (m.clean.any()) o["clean"] = QJsonObject{{"wind", m.clean.wind}, {"others", m.clean.others}};
    }
    if (m.track != kAudioTrack) o["track"] = m.track;
    if (m.beat) o["beat"] = QJsonObject{{"rate", m.beatRate}, {"shift", m.beatShift}};
    return o;
}

Music readMusic(const QJsonObject& o, const QDir& folder) {
    Music m;
    m.file = readFile(o["file"].toObject(), folder);
    m.link = std::max(0, o["link"].toInt());
    m.label = o["label"].toString();
    m.start = m.link ? o["start"].toDouble() : std::max(0.0, o["start"].toDouble());
    m.seconds = o["seconds"].toDouble(-1);
    if (m.link) {
        m.seconds = std::max(0.0, m.seconds);
        const QJsonObject speed = o["speed"].toObject(), clean = o["clean"].toObject();
        m.speed = {std::clamp(speed["start"].toDouble(1), kSlowest, kFastest), std::clamp(speed["end"].toDouble(1), kSlowest, kFastest)};
        m.paceFrom = speed["from"].toDouble();
        m.paceTo = speed["to"].toDouble();
        m.clean = {std::clamp(clean["wind"].toDouble(), 0.0, 1.0), std::clamp(clean["others"].toDouble(), 0.0, 1.0)};
    }
    // In a clip that plays slower, watched time can begin below 0.
    m.from = m.link ? o["from"].toDouble() : std::max(0.0, o["from"].toDouble());
    m.volume = std::clamp(o["volume"].toDouble(1), 0.0, 2.0);
    m.fadeIn = std::clamp(o["fadeIn"].toDouble(), 0.0, kLongestBlend);
    m.fadeOut = std::clamp(o["fadeOut"].toDouble(), 0.0, kLongestBlend);
    m.beat = o["beat"].isObject();
    m.beatRate = std::clamp(o["beat"]["rate"].toInt(), -1, 1);
    m.beatShift = std::clamp(o["beat"]["shift"].toInt(), 0, 15);
    return m;
}

constexpr const char* kBackNames[kTitleBackCount] = {"none", "shadow", "box", "outline"};

QJsonObject writeTitle(const Title& t) {
    QJsonObject o{{"start", t.start}, {"seconds", t.seconds}, {"fade", t.fade}, {"text", t.text}, {"font", t.font}, {"size", t.size},
                  {"bold", t.bold}, {"italic", t.italic}, {"color", t.color.name()}, {"align", t.align},
                  {"back", kBackNames[int(t.back)]}, {"x", t.x}, {"y", t.y}};
    if (!t.label.isEmpty()) o["label"] = t.label;
    if (t.track != kTextTrack) o["track"] = t.track;
    return o;
}

Title readTitle(const QJsonObject& o) {
    Title t;
    t.start = std::max(0.0, o["start"].toDouble());
    t.seconds = std::clamp(o["seconds"].toDouble(t.seconds), 0.1, 3600.0);
    t.fade = std::clamp(o["fade"].toDouble(t.fade), 0.0, kLongestBlend);
    t.text = o["text"].toString();
    t.font = o["font"].toString();
    t.size = std::clamp(o["size"].toDouble(t.size), 1.0, 50.0);
    t.bold = o["bold"].toBool(t.bold);
    t.italic = o["italic"].toBool();
    if (const QColor c = QColor::fromString(o["color"].toString()); c.isValid()) t.color = c;
    t.align = std::clamp(o["align"].toInt(), -1, 1);
    for (int b = 0; b < kTitleBackCount; ++b)
        if (o["back"].toString() == QLatin1String(kBackNames[b])) t.back = TitleBack(b);
    t.x = std::clamp(o["x"].toDouble(0.5), 0.0, 1.0);
    t.y = std::clamp(o["y"].toDouble(0.5), 0.0, 1.0);
    t.label = o["label"].toString();
    return t;
}

QJsonObject writeCaptions(const CaptionStyle& c) {
    return {{"show", c.show}, {"amount", c.amount}, {"size", c.size}, {"rise", c.rise}, {"font", c.font}, {"bold", c.bold},
            {"color", c.color.name()}, {"back", kBackNames[int(c.back)]}};
}

CaptionStyle readCaptions(const QJsonObject& o) {
    CaptionStyle c;
    c.show = o["show"].toBool();
    c.amount = std::clamp(o["amount"].toInt(), 0, 2);
    c.size = std::clamp(o["size"].toDouble(c.size), 2.0, 15.0);
    c.rise = std::clamp(o["rise"].toDouble(c.rise), 0.0, 90.0);
    c.font = o["font"].toString();
    c.bold = o["bold"].toBool(c.bold);
    if (const QColor color = QColor::fromString(o["color"].toString()); color.isValid()) c.color = color;
    for (int b = 0; b < kTitleBackCount; ++b)
        if (o["back"].toString() == QLatin1String(kBackNames[b])) c.back = TitleBack(b);
    return c;
}

QJsonObject writeThumbnail(const Thumbnail& t, const QDir& folder) {
    QJsonArray words;
    for (const Title& w : t.words) words.append(writeTitle(w));
    QJsonObject effects;
    for (size_t i = 0; i < t.effects.amount.size(); ++i)
        if (t.effects.amount[i] > 0) effects[QLatin1String(kEffectNames[i])] = t.effects.amount[i];
    return {{"clip", writeFile(t.clip, folder)}, {"time", t.time}, {"view", writePose(t.pose)}, {"words", words}, {"effects", effects}, {"pop", t.pop}};
}

Thumbnail readThumbnail(const QJsonObject& o, const QDir& folder) {
    Thumbnail t;
    t.clip = readFile(o["clip"].toObject(), folder);
    t.time = std::max(0.0, o["time"].toDouble());
    t.pose = readPose(o["view"].toObject());
    for (const auto& w : o["words"].toArray()) t.words.push_back(readTitle(w.toObject()));
    const QJsonObject effects = o["effects"].toObject();
    for (size_t i = 0; i < t.effects.amount.size(); ++i) t.effects.amount[i] = std::clamp(effects[QLatin1String(kEffectNames[i])].toDouble(), 0.0, 1.0);
    t.pop = std::clamp(o["pop"].toDouble(), 0.0, 1.0);
    return t;
}

constexpr const char* kGaugeNames[kGaugeCount] = {"speed", "route", "elevation"};

QJsonObject writeGps(const Gps& g, const QDir& folder) {
    QJsonArray files;
    for (const QString& f : g.files) files.append(writeFile(f, folder));
    QJsonObject o{{"files", files}, {"miles", g.look.miles}, {"dial", g.look.dial}, {"nearby", g.look.nearby}, {"box", g.look.box}, {"color", g.look.color.name()}};
    for (int k = 0; k < kGaugeCount; ++k) {
        const Gauge& a = g.look.gauges[size_t(k)];
        o[kGaugeNames[k]] = QJsonObject{{"on", a.on}, {"x", a.x}, {"y", a.y}, {"size", a.size}};
    }
    return o;
}

Gps readGps(const QJsonObject& o, const QDir& folder) {
    Gps g;
    for (const auto& v : o["files"].toArray())
        if (const QString f = readFile(v.toObject(), folder); !f.isEmpty()) g.files.push_back(f);
    g.look.miles = o["miles"].toBool();
    g.look.dial = o["dial"].toBool();
    g.look.nearby = o["nearby"].toBool();
    g.look.box = o["box"].toBool();
    if (const QColor c = QColor::fromString(o["color"].toString()); c.isValid()) g.look.color = c;
    for (int k = 0; k < kGaugeCount; ++k) {
        Gauge& a = g.look.gauges[size_t(k)];
        const QJsonObject from = o[kGaugeNames[k]].toObject();
        a.on = from["on"].toBool(a.on);
        a.x = std::clamp(from["x"].toDouble(a.x), 0.0, 1.0);
        a.y = std::clamp(from["y"].toDouble(a.y), 0.0, 1.0);
        a.size = std::clamp(from["size"].toDouble(a.size), kSmallestGauge, kLargestGauge);
    }
    return g;
}

// Versions that only know formats 1 and 2 would quietly turn a drawn curve into a smooth move.
bool hasCurves(const Section& s) {
    return std::any_of(s.track.keys.begin(), s.track.keys.end(), [](const Keyframe& k) { return k.ease == Ease::Curve; });
}

// A clip nobody has set anything on.
Section untouched(const QString& clip) {
    Section s;
    s.clip = clip;
    return s;
}

}  // namespace

bool isEmpty(const Section& s) {
    static const QString empty = QString::fromStdU16String(kEmptyClip.u16string());
    return s.clip == empty;
}

Section emptySpace(double seconds) {
    Section s;
    s.clip = QString::fromStdU16String(kEmptyClip.u16string());
    s.trimEnd = seconds;
    s.id = SectionId::fresh();
    return s;
}

double shapeAspect(const QString& shape) {
    if (shape == "16:9") return 16.0 / 9;
    if (shape == "9:16") return 9.0 / 16;
    if (shape == "1:1") return 1;
    return 0;
}

bool usable(const Output& o) {
    return shapeAspect(o.shape) > 0 && o.lines >= 240 && o.lines <= 4320 && (o.fps == 0 || (o.fps >= 1 && o.fps <= 240));
}

int addTrack(std::vector<Track>& tracks, TrackKind kind) {
    Track t{1, kind};
    for (const Track& x : tracks) t.id = std::max(t.id, x.id + 1);
    const auto taken = [&](const Track& x) { return x.kind == kind && x.number == t.number; };
    while (std::any_of(tracks.begin(), tracks.end(), taken)) ++t.number;
    auto at = kind == TrackKind::Audio ? tracks.end() : kind == TrackKind::Text ? tracks.begin() : std::find_if(tracks.begin(), tracks.end(), [&](const Track& x) { return x.kind == kind; });
    // The first one for photos goes over all video.
    if (at == tracks.end() && kind != TrackKind::Audio) at = std::find_if(tracks.begin(), tracks.end(), [](const Track& x) { return x.kind != TrackKind::Text; });
    tracks.insert(at, t);
    return t.id;
}

int mainCount(const std::vector<Section>& all) {
    return int(std::find_if(all.begin(), all.end(), [](const Section& s) { return s.onTrack != kMainTrack; }) - all.begin());
}

void listSounds(ProjectState& s) {
    for (const Music& m : s.music)
        if (!m.link && !s.sounds.contains(m.file)) s.sounds << m.file;
}

bool saveProject(const QString& file, const ProjectState& s, QString& error) {
    const QDir folder = QFileInfo(file).absoluteDir();
    // Versions before 1.0 would play a sound that was split twice: with its picture as well.
    const bool apart = std::any_of(s.music.begin(), s.music.end(), [](const Music& m) { return m.link > 0; }) ||
                       std::any_of(s.sections.begin(), s.sections.end(), [](const Section& x) { return x.settings.value("soundLink", 0).toInt() > 0; });
    const int onMain = mainCount(s.sections);
    // The sound of a clip too: in a project without tracks it gets a new one when that is opened.
    const bool tracks = s.tracks != usualTracks() || onMain < int(s.sections.size()) || std::any_of(s.titles.begin(), s.titles.end(), [](const Title& t) { return t.track != kTextTrack; }) ||
                        std::any_of(s.music.begin(), s.music.end(), [](const Music& m) { return m.track != kAudioTrack || m.link > 0; });
    const bool single = !apart && !tracks && s.sections.size() == 1 && s.media.size() == 1 && s.media[0] == untouched(s.sections[0].clip) &&
                        s.sections[0].entrance == Blend::None && s.fadeOut == 0 && s.titles.empty() && s.sounds.empty() && s.gps.files.empty() && s.captions == CaptionStyle() && s.sections[0].speed.plain() && !hasCurves(s.sections[0]);
    QJsonObject root;
    int format = tracks ? 5 : apart || std::any_of(s.sections.begin(), s.sections.end(), isEmpty) ? 4 : 3;
    if (std::any_of(s.sections.begin(), s.sections.end(), [](const Section& x) { return x.entrance > Blend::Wipe; })) format = 5;
    if (single) {
        root = writeSection(s.sections[0], folder);
        format = s.sections[0].follow ? 2 : 1;
    } else {
        QJsonArray media, sections;
        for (const Section& m : s.media) media.append(writeSection(m, folder));
        for (int i = 0; i < int(s.sections.size()); ++i) {
            const Section& x = s.sections[size_t(i)];
            QJsonObject o = isEmpty(x) ? QJsonObject{{"empty", x.trimEnd - x.trimStart}} : writeSection(x, folder);
            if (i >= onMain) {
                o["track"] = x.onTrack;
                o["at"] = x.at;
            }
            sections.append(o);
        }
        if (tracks) root["tracks"] = writeTracks(s.tracks);
        root["media"] = media;
        root["sections"] = sections;
        if (s.fadeOut > 0) root["fadeOut"] = s.fadeOut;
        QJsonArray titles;
        for (const Title& t : s.titles) titles.append(writeTitle(t));
        if (!titles.isEmpty()) root["titles"] = titles;
        QJsonArray music;
        for (const Music& m : s.music) music.append(writeMusic(m, folder));
        if (!music.isEmpty()) root["music"] = music;
        QJsonArray sounds;
        for (const QString& f : s.sounds) sounds.append(writeFile(f, folder));
        if (!sounds.isEmpty()) root["sounds"] = sounds;
        if (s.captions != CaptionStyle()) root["captions"] = writeCaptions(s.captions);
        if (!s.gps.files.empty()) root["gps"] = writeGps(s.gps, folder);
        root["clip"] = QJsonObject();  // without it, older versions call the file damaged instead of too new
    }
    root["app"] = "360Editor";
    root["format"] = format;
    root["shape"] = s.output.shape;
    // Older versions leave these alone and choose them at export, as they always did.
    root["lines"] = s.output.lines;
    root["fps"] = s.output.fps;
    if (s.place.time >= 0) root["place"] = QJsonObject{{"media", s.place.media}, {"index", s.place.index}, {"time", s.place.time}};
    // So do these, and an older version that saves the project drops them.
    if (s.thumbnail) root["thumbnail"] = writeThumbnail(*s.thumbnail, folder);
    if (s.publish != Publish()) root["publish"] = QJsonObject{{"title", s.publish.title}, {"description", s.publish.description}, {"tags", s.publish.tags}, {"playlist", s.publish.playlist}};
    QJsonArray chapters;
    for (const Chapter& c : s.chapters) chapters.append(QJsonObject{{"start", c.start}, {"name", c.name}});
    if (!chapters.isEmpty()) root["chapters"] = chapters;
    // Written to one side and then swapped in, so a failed save never damages the last good one.
    QSaveFile out(file);
    const QByteArray json = QJsonDocument(root).toJson(format > 1 ? QJsonDocument::Compact : QJsonDocument::Indented);
    if (out.open(QIODevice::WriteOnly) && out.write(json) == json.size() && out.commit()) return true;
    error = tr("The project could not be saved: %1").arg(out.errorString());
    return false;
}

std::optional<ProjectState> loadProject(const QString& file, QString& error) {
    QFile in(file);
    if (!in.open(QIODevice::ReadOnly)) {
        error = tr("The project could not be opened: %1").arg(in.errorString());
        return {};
    }
    const QJsonObject root = QJsonDocument::fromJson(in.readAll()).object();
    const QString damaged = tr("This file is damaged, or is not a 360Editor project.");
    if (root["app"].toString() != "360Editor" || !root["clip"].isObject()) {
        error = damaged;
        return {};
    }
    const int format = root["format"].toInt();
    if (format > kFormat) {
        error = tr("This project was saved by a newer version of 360Editor. Open it with that version.");
        return {};
    }
    const QDir folder = QFileInfo(file).absoluteDir();
    ProjectState s;
    if (const QString shape = root["shape"].toString(); shapeAspect(shape) > 0) s.output.shape = shape;
    if (const Output o{s.output.shape, root["lines"].toInt(s.output.lines), root["fps"].toDouble()}; usable(o)) s.output = o;
    if (const QJsonObject p = root["place"].toObject(); !p.isEmpty())
        s.place = {p["media"].toBool(), std::max(0, p["index"].toInt()), p["time"].toDouble(-1)};
    if (root["thumbnail"].isObject()) s.thumbnail = readThumbnail(root["thumbnail"].toObject(), folder);
    const QJsonObject publish = root["publish"].toObject();
    s.publish = {publish["title"].toString(), publish["description"].toString(), publish["tags"].toString(), publish["playlist"].toString()};
    for (const auto& c : root["chapters"].toArray()) s.chapters.push_back({std::max(0.0, c.toObject()["start"].toDouble()), c.toObject()["name"].toString()});
    std::stable_sort(s.chapters.begin(), s.chapters.end(), [](const Chapter& a, const Chapter& b) { return a.start < b.start; });
    if (format < 3) {
        s.sections.push_back(readSection(root, folder));
        s.media.push_back(untouched(s.sections[0].clip));
        return s;
    }
    const auto has = [&](const QString& clip) {
        return std::any_of(s.media.begin(), s.media.end(), [&](const Section& m) { return m.clip == clip; });
    };
    if (root.contains("tracks")) s.tracks = readTracks(root["tracks"].toArray());
    for (const auto& v : root["media"].toArray())
        if (Section m = readSection(v.toObject(), folder); !m.clip.isEmpty() && !has(m.clip)) s.media.push_back(std::move(m));
    for (const auto& v : root["sections"].toArray()) {
        if (const double seconds = v.toObject()["empty"].toDouble(); seconds > 0) {
            s.sections.push_back(emptySpace(std::min(seconds, kEmptyLength)));
            continue;
        }
        Section x = readSection(v.toObject(), folder);
        if (x.clip.isEmpty()) continue;
        if (!has(x.clip)) s.media.push_back(untouched(x.clip));
        if (const Track* t = trackOf(s.tracks, v.toObject()["track"].toInt()); t && holdsClips(t->kind) && t->id != kMainTrack) {
            x.onTrack = t->id;
            x.at = std::max(0.0, v.toObject()["at"].toDouble());
        }
        s.sections.push_back(std::move(x));
    }
    std::stable_partition(s.sections.begin(), s.sections.end(), [](const Section& x) { return x.onTrack == kMainTrack; });
    s.fadeOut = std::clamp(root["fadeOut"].toDouble(), 0.0, kLongestBlend);
    for (const auto& v : root["titles"].toArray()) {
        s.titles.push_back(readTitle(v.toObject()));
        s.titles.back().track = trackFor(s, TrackKind::Text, v.toObject()["track"].toInt(kTextTrack));
    }
    // The sound of clips had a row of its own before there were tracks.
    int ofClips = 0;
    for (const auto& v : root["music"].toArray()) {
        Music m = readMusic(v.toObject(), folder);
        if (m.file.isEmpty()) continue;
        if (format < 5 && m.link && !ofClips) ofClips = addTrack(s.tracks, TrackKind::Audio);
        m.track = format < 5 && m.link ? ofClips : trackFor(s, TrackKind::Audio, v.toObject()["track"].toInt(kAudioTrack));
        s.music.push_back(std::move(m));
    }
    for (const auto& v : root["sounds"].toArray())
        if (const QString f = readFile(v.toObject(), folder); !f.isEmpty() && !s.sounds.contains(f)) s.sounds << f;
    listSounds(s);  // projects from before 1.0 have no list
    if (root["captions"].isObject()) s.captions = readCaptions(root["captions"].toObject());
    s.gps = readGps(root["gps"].toObject(), folder);
    if (s.media.empty() && !root["media"].isArray()) {
        error = damaged;
        return {};
    }
    return s;
}

QString missingClip(const ProjectState& s) {
    for (const Section& m : s.media)
        if (!QFileInfo::exists(m.clip)) return m.clip;
    return {};
}

void moveClip(ProjectState& s, const QString& from, const QString& to) {
    const QDir folder = QFileInfo(to).absoluteDir();
    for (auto* list : {&s.media, &s.sections})
        for (Section& x : *list) {
            if (x.clip == from) x.clip = to;
            else if (!isEmpty(x) && !QFileInfo::exists(x.clip))
                if (const QFileInfo beside(folder, QFileInfo(x.clip).fileName()); beside.isFile()) x.clip = beside.absoluteFilePath();
        }
    for (Music& m : s.music) {
        if (!m.link) continue;
        if (m.file == from) m.file = to;
        else if (const QFileInfo beside(folder, QFileInfo(m.file).fileName()); !QFileInfo::exists(m.file) && beside.isFile()) m.file = beside.absoluteFilePath();
    }
    if (s.thumbnail) {
        if (s.thumbnail->clip == from) s.thumbnail->clip = to;
        else if (const QFileInfo beside(folder, QFileInfo(s.thumbnail->clip).fileName()); !QFileInfo::exists(s.thumbnail->clip) && beside.isFile()) s.thumbnail->clip = beside.absoluteFilePath();
    }
    // Two entries may have turned out to be the same file.
    for (size_t i = 0; i < s.media.size(); ++i)
        for (size_t j = s.media.size(); --j > i;)
            if (s.media[j].clip == s.media[i].clip) s.media.erase(s.media.begin() + ptrdiff_t(j));
}

}  // namespace e360
