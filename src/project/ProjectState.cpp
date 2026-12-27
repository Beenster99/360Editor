#include "project/ProjectState.h"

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

// 2 added the followed subject. Projects without one are still written as 1, which older versions open.
constexpr int kFormat = 2;
constexpr const char* kEaseNames[kEaseCount] = {"smooth", "linear", "easeIn", "easeOut", "hold"};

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

}  // namespace

double shapeAspect(const QString& shape) {
    if (shape == "16:9") return 16.0 / 9;
    if (shape == "9:16") return 9.0 / 16;
    if (shape == "1:1") return 1;
    return 0;
}

bool saveProject(const QString& file, const ProjectState& s, QString& error) {
    QJsonArray keys;
    for (const Keyframe& k : s.track.keys) {
        QJsonObject o = writePose(k.pose);
        o["time"] = k.time;
        o["ease"] = kEaseNames[int(k.ease)];
        keys.append(o);
    }
    QJsonObject trim{{"start", s.trimStart}};
    if (s.trimEnd >= 0) trim["end"] = s.trimEnd;
    QJsonObject root{
        {"app", "360Editor"},
        {"format", s.follow ? kFormat : 1},
        {"clip", QJsonObject{{"path", s.clip}, {"relative", QFileInfo(file).absoluteDir().relativeFilePath(s.clip)}}},
        {"lensSwapped", s.lensSwapped},
        {"trim", trim},
        {"shape", s.shape},
        {"camera", QJsonObject{{"still", writePose(s.track.still)}, {"keyframes", keys}}},
        {"stabilise", QJsonObject{{"steady", s.stabilize.steady}, {"level", s.stabilize.level},
                                  {"lockDirection", s.stabilize.lockDirection}, {"smoothness", s.stabilize.smoothness}}},
        {"settings", QJsonObject::fromVariantMap(s.settings)}};
    if (s.follow) root["follow"] = writeFollow(*s.follow);
    // Written to one side and then swapped in, so a failed save never damages the last good one.
    QSaveFile out(file);
    const QByteArray json = QJsonDocument(root).toJson(s.follow ? QJsonDocument::Compact : QJsonDocument::Indented);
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
    if (root["app"].toString() != "360Editor" || !root["clip"].isObject()) {
        error = tr("This file is damaged, or is not a 360Editor project.");
        return {};
    }
    if (root["format"].toInt() > kFormat) {
        error = tr("This project was saved by a newer version of 360Editor. Open it with that version.");
        return {};
    }
    ProjectState s;
    const QJsonObject clip = root["clip"].toObject();
    s.clip = clip["path"].toString();
    if (!QFileInfo::exists(s.clip)) {
        const QDir dir = QFileInfo(file).absoluteDir();
        const QString relative = clip["relative"].toString();
        for (const QString& c : {relative, QFileInfo(relative).fileName()})
            if (!c.isEmpty() && QFileInfo(dir, c).isFile()) {
                s.clip = QDir::cleanPath(dir.absoluteFilePath(c));
                break;
            }
    }
    s.lensSwapped = root["lensSwapped"].toBool();
    s.trimStart = std::max(0.0, root["trim"]["start"].toDouble());
    s.trimEnd = root["trim"]["end"].toDouble(-1);
    if (s.trimEnd <= s.trimStart) s.trimEnd = -1;
    if (const QString shape = root["shape"].toString(); shapeAspect(shape) > 0) s.shape = shape;
    const QJsonObject camera = root["camera"].toObject();
    s.track.still = readPose(camera["still"].toObject());
    for (const auto& v : camera["keyframes"].toArray()) {
        const QJsonObject o = v.toObject();
        if (!o["time"].isDouble() || o["time"].toDouble() < 0) continue;
        Keyframe k{o["time"].toDouble(), readPose(o), Ease::Smooth};
        for (int e = 0; e < kEaseCount; ++e)
            if (o["ease"].toString() == QLatin1String(kEaseNames[e])) k.ease = Ease(e);
        s.track.insert(k);
    }
    if (root["follow"].isObject()) s.follow = readFollow(root["follow"].toObject());
    const QJsonObject st = root["stabilise"].toObject();
    s.stabilize.steady = st["steady"].toBool(s.stabilize.steady);
    s.stabilize.level = st["level"].toBool(s.stabilize.level);
    s.stabilize.lockDirection = st["lockDirection"].toBool(s.stabilize.lockDirection);
    s.stabilize.smoothness = std::clamp(st["smoothness"].toDouble(s.stabilize.smoothness), 0.0, 1.0);
    s.settings = root["settings"].toObject().toVariantMap();
    return s;
}

}  // namespace e360
