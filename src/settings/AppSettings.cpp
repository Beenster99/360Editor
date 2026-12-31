#include "settings/AppSettings.h"

#include <QDir>
#include <QSettings>
#include <QStandardPaths>
#include <algorithm>
#include <cmath>
#include <tuple>

namespace e360 {
namespace {

const QString kGroup = "app";

QString usual(const QString& id) {
    const auto place = [](QStandardPaths::StandardLocation where) {
        const QString folder = QStandardPaths::writableLocation(where);
        return folder.isEmpty() || !QDir(folder).exists() ? QDir::homePath() : folder;
    };
    if (id == "projects") return place(QStandardPaths::DocumentsLocation);
    if (id == "photos") return place(QStandardPaths::PicturesLocation) + "/360Editor";
    if (id == "voice") return place(QStandardPaths::MusicLocation) + "/360Editor voice-over";
    return place(QStandardPaths::MoviesLocation);
}

}  // namespace

AppSettings::AppSettings(QObject* parent) : QObject(parent) {
    QSettings s;
    s.beginGroup(kGroup);
    Values v;
    v.openLast = s.value("openLast", v.openLast).toBool();
    v.format = s.value("format", v.format).toInt();
    v.quality = s.value("quality", v.quality).toInt();
    v.shape = s.value("shape", v.shape).toString();
    v.lines = s.value("lines", v.lines).toInt();
    v.fps = s.value("fps", v.fps).toDouble();
    v.steady = s.value("steady", v.steady).toBool();
    v.level = s.value("level", v.level).toBool();
    v.playMemory = s.value("playMemory", v.playMemory).toInt();
    v.keepOpen = s.value("keepOpen", v.keepOpen).toInt();
    v.graphics = s.value("graphics", v.graphics).toInt();
    v.chosen = s.value("folders").toMap();
    m_now = sound(v);
}

AppSettings::Values AppSettings::sound(Values v) {
    const Values usual;
    if (v.format < 0 || v.format > 3) v.format = usual.format;
    if (v.quality < 0 || v.quality > 2) v.quality = usual.quality;
    if (!QStringList{"16:9", "9:16", "1:1"}.contains(v.shape)) v.shape = usual.shape;
    if (v.lines != 2160 && v.lines != 1440 && v.lines != 1080) v.lines = usual.lines;
    if (!std::isfinite(v.fps) || v.fps < 0 || v.fps > 240) v.fps = usual.fps;
    v.playMemory = std::clamp(v.playMemory, kLeastMemory, kMostMemory);
    v.keepOpen = std::clamp(v.keepOpen, 0, kMostOpen);
    if (v.graphics < Everything || v.graphics > AsLittleAsPossible) v.graphics = usual.graphics;
    return v;
}

void AppSettings::take(const Values& wanted) {
    const Values next = sound(wanted);
    if (next == m_now) return;
    m_now = next;
    QSettings s;
    s.beginGroup(kGroup);
    s.setValue("openLast", m_now.openLast);
    s.setValue("format", m_now.format);
    s.setValue("quality", m_now.quality);
    s.setValue("shape", m_now.shape);
    s.setValue("lines", m_now.lines);
    s.setValue("fps", m_now.fps);
    s.setValue("steady", m_now.steady);
    s.setValue("level", m_now.level);
    s.setValue("playMemory", m_now.playMemory);
    s.setValue("keepOpen", m_now.keepOpen);
    s.setValue("graphics", m_now.graphics);
    s.setValue("folders", m_now.chosen);
    emit changed();
}

QString AppSettings::panels() const { return QSettings().value("window/panels").toString(); }
QString AppSettings::panelLayouts() const { return QSettings().value("window/layouts").toString(); }
void AppSettings::keepPanels(const QString& now, const QString& layouts) {
    QSettings s;
    s.setValue("window/panels", now);
    s.setValue("window/layouts", layouts);
}

QString AppSettings::folder(const QString& id) const {
    const QString chosen = m_now.chosen.value(id).toString();
    return !chosen.isEmpty() && QDir(chosen).exists() ? chosen : usual(id);
}

void AppSettings::setFolder(const QString& id, const QUrl& folder) {
    Values next = m_now;
    if (folder.toLocalFile().isEmpty()) next.chosen.remove(id);
    else next.chosen[id] = QDir(folder.toLocalFile()).absolutePath();
    take(next);
}

QVariantList AppSettings::folders() const {
    QVariantList out;
    for (const auto& [id, name, about] : {std::tuple{QString("projects"), tr("Projects"), tr("Where a new project is saved")},
                                          {QString("footage"), tr("Footage"), tr("Where Open and Import look first")},
                                          {QString("videos"), tr("Finished videos"), tr("Exports, and folders for YouTube or another editor")},
                                          {QString("photos"), tr("Finished photos"), tr("Photos you export")},
                                          {QString("voice"), tr("Voice-overs"), tr("Sound files of voices made with AI")}}) {
        const QString wanted = m_now.chosen.value(id).toString(), path = wanted.isEmpty() ? usual(id) : wanted;
        const bool there = QDir(path).exists();
        out << QVariantMap{{"id", id}, {"name", name}, {"about", about}, {"path", QDir::toNativeSeparators(path)}, {"url", QUrl::fromLocalFile(path)},
                           {"chosen", !wanted.isEmpty()}, {"missing", !wanted.isEmpty() && !there}, {"there", there}};
    }
    return out;
}

QUrl AppSettings::dataFolder() const { return QUrl::fromLocalFile(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)); }

void AppSettings::reset() { take({}); }

}  // namespace e360
