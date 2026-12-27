#include "export/Exporter.h"

#include "app/Player.h"

#include <QDir>
#include <QFileInfo>
#include <QOffscreenSurface>
#include <QStandardPaths>
#include <QStorageInfo>
#include <algorithm>
#include <cmath>

namespace e360 {
namespace {

constexpr int kShortSide[] = {2160, 1440, 1080};
constexpr VideoCodec kFormats[] = {VideoCodec::H265, VideoCodec::H264, VideoCodec::H265Ten, VideoCodec::ProRes};  // as formats()
constexpr double kRates[] = {0, 24000 / 1001.0, 24, 25, 30000 / 1001.0, 30, 50, 60000 / 1001.0, 60};

std::filesystem::path toPath(const QUrl& url) { return std::filesystem::path(url.toLocalFile().toStdU16String()); }

}  // namespace

Exporter::Exporter(Player* player, QObject* parent) : QObject(parent), m_player(player) {
#ifndef Q_OS_WIN
    m_surface = std::make_unique<QOffscreenSurface>();
    m_surface->create();
#endif
    connect(player, &Player::clipChanged, this, &Exporter::settingsChanged);
    connect(player, &Player::stabilizeChanged, this, &Exporter::settingsChanged);
}

Exporter::~Exporter() {
    m_cancel = true;
    if (m_thread.joinable()) m_thread.join();
}

QSize Exporter::pixels(int size) const {
    const int s = kShortSide[std::clamp(size, 0, int(std::size(kShortSide)) - 1)];
    if (m_shape == "9:16") return {s, s * 16 / 9};
    if (m_shape == "1:1") return {s, s};
    return {s * 16 / 9, s};
}

QStringList Exporter::sizes() const {
    QStringList out;
    const char* names[] = {"4K", "1440p", "1080p"};
    for (int i = 0; i < int(std::size(kShortSide)); ++i) {
        const QSize p = pixels(i);
        out << QStringLiteral("%1 (%2 × %3)").arg(QString::fromLatin1(names[i])).arg(p.width()).arg(p.height());
    }
    return out;
}

QStringList Exporter::formats() const {
    return {tr("H.265: smaller files"), tr("H.264: plays everywhere"), tr("H.265 10-bit: smoother skies"), tr("ProRes 422 HQ: for editing, very large")};
}

int Exporter::format() const { return int(std::find(std::begin(kFormats), std::end(kFormats), m_codec) - std::begin(kFormats)); }

void Exporter::setFormat(int index) {
    if (index >= 0 && index < int(std::size(kFormats))) setCodec(kFormats[index]);
}

QStringList Exporter::rates() const {
    QStringList out{tr("Same as the clip")};
    for (size_t i = 1; i < std::size(kRates); ++i) out << tr("%1 fps").arg(QString::number(kRates[i], 'g', 4));
    return out;
}

double Exporter::fps() const {
    const double chosen = kRates[std::clamp(m_rate, 0, int(std::size(kRates)) - 1)];
    return chosen > 0 ? chosen : m_player->fps();
}

double Exporter::seconds() const {
    const double whole = m_player->duration();
    return std::max(0.0, (m_end > 0 ? std::min(m_end, whole) : whole) - m_start);
}

int64_t Exporter::bitRate() const {
    // Bits for each pixel shown. H.264 needs about half as much again for the same picture.
    // ProRes always takes about this much, whatever is in the picture.
    if (m_codec == VideoCodec::ProRes) return int64_t(double(pixels(m_size).width()) * pixels(m_size).height() * fps() * 3.55);
    constexpr double kBits[] = {0.10, 0.20, 0.32};
    const QSize p = pixels(m_size);
    // Neighbouring frames differ less at high rates, so twice the frames need fewer than twice the bits.
    const double frames = std::pow(std::max(1.0, fps()) / 30, 0.75) * 30;
    const double bits = double(p.width()) * p.height() * frames * kBits[std::clamp(m_quality, 0, 2)] * (m_codec == VideoCodec::H264 ? 1.5 : 1);
    return int64_t(std::clamp(bits, 4e6, 200e6));
}

double Exporter::megabytes() const { return seconds() * (double(bitRate()) + (!m_sound ? 0 : m_codec == VideoCodec::ProRes ? 1536e3 : 256e3)) / 8e6; }

QUrl Exporter::suggestedFile() const {
    QString folder = QStandardPaths::writableLocation(QStandardPaths::MoviesLocation);
    if (folder.isEmpty() || !QDir(folder).exists()) folder = QDir::homePath();
    const QString base = folder + '/' + QFileInfo(m_player->title()).completeBaseName() + tr(" reframed");
    QString name = base + suffix();
    for (int i = 2; QFileInfo::exists(name); ++i) name = QStringLiteral("%1 %2%3").arg(base).arg(i).arg(suffix());
    return QUrl::fromLocalFile(name);
}

double Exporter::freeMegabytes(const QUrl& file) const {
    const QStorageInfo disk(QFileInfo(file.toLocalFile()).absolutePath());
    return disk.isValid() && disk.isReady() ? double(disk.bytesAvailable()) / 1e6 : -1;
}

bool Exporter::ready() const { return m_player->loaded() && !m_player->loading() && m_player->motion() != "reading"; }

void Exporter::clearResult() {
    if (m_running) return;
    m_error.clear();
    m_warning.clear();
    m_result.clear();
    emit runningChanged();
}

void Exporter::run(const QUrl& file) {
    if (m_running || !ready()) return;
    if (m_thread.joinable()) m_thread.join();
    m_player->pause();
    emit starting();

    ExportSettings s;
    s.clip = m_player->file();  // never the small preview file
    s.output = toPath(file);
    s.reader.sphere.swapLenses = m_player->lensSwapped();
    s.camera = m_camera;
    if (!s.camera && m_player->view()) s.camera = [pose = m_player->view()->pose()](double) { return pose; };
    s.stabilizer = m_player->stabilizer();
    s.stabilize = m_player->stabilizeSettings();
    if (const SphereView* view = m_player->view()) {
        s.join = view->join();
        s.look = view->look();
    }
    s.start = m_start;
    s.end = m_end;
    s.width = pixels(m_size).width();
    s.height = pixels(m_size).height();
    s.fps = kRates[std::clamp(m_rate, 0, int(std::size(kRates)) - 1)];
    s.codec = m_codec;
    s.bitRate = bitRate();
    s.sound = m_sound;
    s.encoder = m_forcedEncoder;

    m_cancel = false;
    m_running = true;
    m_progress = 0;
    m_secondsLeft = -1;
    m_encoder.clear();
    m_error.clear();
    m_warning.clear();
    m_result.clear();
    m_elapsed.start();
    emit runningChanged();
    emit progressChanged();
    m_thread = std::thread([this, s = std::move(s)] {
        QElapsedTimer sinceReport;
        const auto progress = [&](int64_t done, int64_t total, const std::string& encoder) {
            if (sinceReport.isValid() && sinceReport.elapsed() < 100 && done < total) return;
            sinceReport.start();
            QMetaObject::invokeMethod(this, [=, this, name = QString::fromStdString(encoder)] { onProgress(done, total, name); },
                                      Qt::QueuedConnection);
        };
        const ExportResult r = runExport(s, m_surface.get(), m_cancel, progress);
        QMetaObject::invokeMethod(this, [this, r] { onFinished(r); }, Qt::QueuedConnection);
    });
}

void Exporter::onProgress(int64_t done, int64_t total, const QString& encoder) {
    m_progress = double(done) / double(total);
    m_encoder = encoder;
    // The first moments are not typical.
    const double spent = double(m_elapsed.elapsed()) / 1000;
    m_secondsLeft = spent > 3 && done > 0 ? spent * double(total - done) / double(done) : -1;
    emit progressChanged();
}

void Exporter::onFinished(const ExportResult& r) {
    m_thread.join();
    m_running = false;
    m_error = QString::fromStdString(r.error);
    m_warning = QString::fromStdString(r.warning);
    if (r.ok) m_result = QUrl::fromLocalFile(QString::fromStdU16String(r.output.generic_u16string()));
    emit runningChanged();
    emit finished(r.ok);
}

}  // namespace e360
