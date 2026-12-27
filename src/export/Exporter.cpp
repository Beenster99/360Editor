#include "export/Exporter.h"

#include <QDir>
#include <QFileInfo>
#include <QOffscreenSurface>
#include <QStandardPaths>
#include <QStorageInfo>
#include <algorithm>
#include <cmath>
#include <span>

namespace e360 {
namespace {

constexpr int kShortSide[] = {2160, 1440, 1080};
constexpr VideoCodec kFormats[] = {VideoCodec::H265, VideoCodec::H264, VideoCodec::H265Ten, VideoCodec::ProRes};  // as formats()
constexpr double kRates[] = {0, 24000 / 1001.0, 24, 25, 30000 / 1001.0, 30, 50, 60000 / 1001.0, 60};

std::filesystem::path toPath(const QUrl& url) { return std::filesystem::path(url.toLocalFile().toStdU16String()); }

}  // namespace

Exporter::Exporter(QObject* parent) : QObject(parent) {
#ifndef Q_OS_WIN
    m_surface = std::make_unique<QOffscreenSurface>();
    m_surface->create();
#endif
}

Exporter::~Exporter() {
    m_cancel = true;
    if (m_thread.joinable()) m_thread.join();
}

void Exporter::setSubject(const Subject& s) {
    const bool asked = s.lines != m_subject.lines || s.rate != m_subject.rate;
    change(m_subject, s);
    if (asked) matchProject();
}

void Exporter::matchProject() {
    // The nearest there is, should a project ask for something else.
    const auto nearest = [](const auto& list, double wanted) {
        return int(std::min_element(std::begin(list), std::end(list), [&](double a, double b) { return std::abs(a - wanted) < std::abs(b - wanted); }) - std::begin(list));
    };
    setSize(nearest(kShortSide, m_subject.lines));
    setRate(m_subject.rate > 0 ? 1 + nearest(std::span(kRates).subspan(1), m_subject.rate) : 0);
}

QList<int> Exporter::sizeLines() const { return {std::begin(kShortSide), std::end(kShortSide)}; }
QList<double> Exporter::rateValues() const { return {std::begin(kRates), std::end(kRates)}; }

QSize Exporter::pixels(int size) const {
    const int s = kShortSide[std::clamp(size, 0, int(std::size(kShortSide)) - 1)];
    if (m_subject.shape == "9:16") return {s, s * 16 / 9};
    if (m_subject.shape == "1:1") return {s, s};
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
    QStringList out{tr("Same as the footage")};
    for (size_t i = 1; i < std::size(kRates); ++i) out << tr("%1 fps").arg(QString::number(kRates[i], 'g', 4));
    return out;
}

double Exporter::fps() const {
    const double chosen = kRates[std::clamp(m_rate, 0, int(std::size(kRates)) - 1)];
    return chosen > 0 ? chosen : m_subject.fps;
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
    const QString base = folder + '/' + m_subject.name + tr(" reframed");
    QString name = base + suffix();
    for (int i = 2; QFileInfo::exists(name); ++i) name = QStringLiteral("%1 %2%3").arg(base).arg(i).arg(suffix());
    return QUrl::fromLocalFile(name);
}

double Exporter::freeMegabytes(const QUrl& file) const {
    const QStorageInfo disk(QFileInfo(file.toLocalFile()).absolutePath());
    return disk.isValid() && disk.isReady() ? double(disk.bytesAvailable()) / 1e6 : -1;
}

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
    ExportSettings s;
    if (m_parts) s.parts = m_parts();
    if (m_overlays) s.overlays = m_overlays();
    if (m_music) s.music = m_music(s.warning);
    s.output = toPath(file);
    s.width = pixels(m_size).width();
    s.height = pixels(m_size).height();
    s.fps = fps();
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
