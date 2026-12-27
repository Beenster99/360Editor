#include "export/PhotoExporter.h"

#include <QDir>
#include <QOffscreenSurface>
#include <QStandardPaths>
#include <algorithm>
#include <cmath>

namespace e360 {
namespace {

constexpr int kLines[] = {4320, 2160, 1440, 1080};
constexpr const char* kNames[] = {"8K", "4K", "1440p", "1080p"};

}  // namespace

PhotoExporter::PhotoExporter(QObject* parent) : QObject(parent) {
#ifndef Q_OS_WIN
    m_surface = std::make_unique<QOffscreenSurface>();
    m_surface->create();
#endif
    QString pictures = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    if (pictures.isEmpty() || !QDir(pictures).exists()) pictures = QDir::homePath();
    m_folder = QUrl::fromLocalFile(pictures + "/360Editor");
}

PhotoExporter::~PhotoExporter() {
    m_cancel = true;
    if (m_thread.joinable()) m_thread.join();
}

int PhotoExporter::count() const {
    if (onlyCurrent()) return !m_sphere || m_subject.currentSphere ? 1 : 0;
    return m_sphere ? m_subject.spheres : m_subject.all;
}

int PhotoExporter::leftOut() const { return !m_sphere ? 0 : onlyCurrent() ? 1 - count() : m_subject.all - m_subject.spheres; }

QStringList PhotoExporter::sizes() const {
    QStringList out;
    for (size_t i = 0; i < std::size(kLines); ++i) {
        const double w = kLines[i] * std::max(1.0, m_subject.aspect), h = kLines[i] / std::min(1.0, m_subject.aspect);
        out << QStringLiteral("%1 (%2 × %3)").arg(QString::fromLatin1(kNames[i])).arg(std::lround(w)).arg(std::lround(h));
    }
    return out;
}

void PhotoExporter::setSize(int v) {
    if (v >= 0 && v < int(std::size(kLines))) change(m_size, v);
}

void PhotoExporter::clearResult() {
    if (m_running) return;
    m_finished = false;
    m_result = {};
    emit runningChanged();
}

void PhotoExporter::run() {
    if (m_running || !m_photos || count() == 0 || !ready()) return;
    if (m_thread.joinable()) m_thread.join();
    PhotoSettings s;
    s.photos = m_photos(onlyCurrent(), m_sphere);
    s.folder = std::filesystem::path(m_folder.toLocalFile().toStdU16String());
    s.sphere = m_sphere;
    s.aspect = m_subject.aspect;
    s.lines = kLines[m_size];
    s.png = m_png;
    m_cancel = false;
    m_running = true;
    m_finished = false;
    m_result = {};
    m_done = 0;
    m_total = int(s.photos.size());
    emit runningChanged();
    emit progressChanged();
    m_thread = std::thread([this, s = std::move(s)] {
        const PhotoResult r = runPhotos(s, m_surface.get(), m_cancel, [this](int done, int total) {
            QMetaObject::invokeMethod(this, [this, done, total] {
                m_done = done;
                m_total = total;
                emit progressChanged();
            }, Qt::QueuedConnection);
        });
        QMetaObject::invokeMethod(this, [this, r] {
            m_result = r;
            m_running = false;
            m_finished = true;
            emit runningChanged();
        }, Qt::QueuedConnection);
    });
}

}  // namespace e360
