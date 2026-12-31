#include "export/Exporter.h"

#include <QDir>
#include <QFileInfo>
#include <QOffscreenSurface>
#include <QSettings>
#include <QStandardPaths>
#include <QStorageInfo>
#include <algorithm>
#include <cmath>
#include <span>
#include <tuple>
#include <utility>

namespace e360 {
namespace {

constexpr int kShortSide[] = {2160, 1440, 1080};
constexpr VideoCodec kFormats[] = {VideoCodec::H265, VideoCodec::H264, VideoCodec::H265Ten, VideoCodec::ProRes};  // as formats()
constexpr double kRates[] = {0, 24000 / 1001.0, 24, 25, 30000 / 1001.0, 30, 50, 60000 / 1001.0, 60};

// What YouTube asks for in H.264, for the sizes above: up to 30 pictures a second, and more.
// https://support.google.com/youtube/answer/1722171, read on 27 December 2026. The top of each range.
constexpr int64_t kYoutubeBits[][2] = {{45'000'000, 68'000'000}, {16'000'000, 24'000'000}, {8'000'000, 12'000'000}};
const char* const kLikesYoutube = "export/youtube";

constexpr int kSphereHigh[] = {3840, 2880, 1920};  // of a 360 video, for the same sizes
const QString kSphere = QStringLiteral("360");

// This name, or the first with a number that nothing has and nothing in the queue will have.
QString unused(const QString& base, const QString& suffix, const std::function<bool(const QUrl&)>& promised) {
    QString name = base + suffix;
    for (int i = 2; QFileInfo::exists(name) || promised(QUrl::fromLocalFile(name)); ++i) name = QStringLiteral("%1 %2%3").arg(base).arg(i).arg(suffix);
    return name;
}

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
    const bool asked = s.lines != m_subject.lines || s.rate != m_subject.rate || s.shape != m_subject.shape;
    change(m_subject, s);
    if (asked) matchProject();
    else if (!s.sphere) setShape(kSphere, false);
}

void Exporter::matchProject() {
    // The nearest there is, should a project ask for something else.
    const auto nearest = [](const auto& list, double wanted) {
        return int(std::min_element(std::begin(list), std::end(list), [&](double a, double b) { return std::abs(a - wanted) < std::abs(b - wanted); }) - std::begin(list));
    };
    setSize(nearest(kShortSide, m_subject.lines));
    setRate(m_subject.rate > 0 ? 1 + nearest(std::span(kRates).subspan(1), m_subject.rate) : 0);
    m_handoff = m_youtube = false;
    change(m_shapes, {m_subject.shape});
    emit settingsChanged();
}

void Exporter::setYoutube(bool v) {
    if (v == m_youtube) return;
    if (v) {
        setHandoff(false);
        m_before = {m_size, m_shapes};
        m_size = 0;  // YouTube gives a 4K video more bits, which shows on smaller screens too
        m_shapes = {"16:9"};
    } else std::tie(m_size, m_shapes) = m_before;
    m_youtube = v;
    emit settingsChanged();
}

void Exporter::chooseYoutube(bool v) {
    setYoutube(v);
    QSettings().setValue(kLikesYoutube, v);
}

void Exporter::startAfresh() {
    matchProject();
    setYoutube(QSettings().value(kLikesYoutube).toBool());
}

QList<int> Exporter::sizeLines() const { return {std::begin(kShortSide), std::end(kShortSide)}; }
QList<double> Exporter::rateValues() const { return {std::begin(kRates), std::end(kRates)}; }

QSize Exporter::pixels(const QString& shape, int size) const {
    const int at = std::clamp(size, 0, int(std::size(kShortSide)) - 1), s = kShortSide[at];
    if (shape == "9:16") return {s, s * 16 / 9};
    if (shape == "1:1") return {s, s};
    if (shape == kSphere) {
        // Graphics cards make H.264 no wider than 4096.
        const int high = kSphereHigh[codec() == VideoCodec::H264 ? int(std::size(kSphereHigh)) - 1 : at];
        return {high * 2, high};
    }
    return {s * 16 / 9, s};
}

void Exporter::setShape(const QString& shape, bool wanted) {
    QStringList shapes;
    for (const QString& s : {QString("16:9"), QString("9:16"), QString("1:1"), kSphere})
        if (s == shape ? wanted && (s != kSphere || m_subject.sphere) : m_shapes.contains(s)) shapes << s;
    if (shapes.isEmpty()) shapes << (shape == kSphere ? m_subject.shape : shape);
    change(m_shapes, shapes);
}

void Exporter::setHandoff(bool v) {
    if (v) setYoutube(false);
    if (v) change(m_shapes, {m_subject.shape});
    change(m_handoff, v);
}

QStringList Exporter::sizes() const {
    QStringList out;
    const bool sphere = m_shapes == QStringList{kSphere};
    const char* names[] = {"4K", "1440p", "1080p"};
    const char* wide[] = {"8K", "5.7K", "4K"};
    for (int i = 0; i < int(std::size(kShortSide)); ++i) {
        const QString name = QString::fromLatin1(sphere ? wide[codec() == VideoCodec::H264 ? 2 : i] : names[i]);
        const QSize p = pixels(m_shapes.first(), i);
        // Files of several shapes have no size in common.
        out << (m_shapes.size() > 1 ? name : QStringLiteral("%1 (%2 × %3)").arg(name).arg(p.width()).arg(p.height()));
    }
    return out;
}

QStringList Exporter::formats() const {
    return {tr("H.265: smaller files"), tr("H.264: plays everywhere"), tr("H.265 10-bit: smoother skies"), tr("ProRes 422 HQ: for editing, very large")};
}

int Exporter::format() const { return int(std::find(std::begin(kFormats), std::end(kFormats), codec()) - std::begin(kFormats)); }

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

int64_t Exporter::bitRate(const QString& shape) const {
    if (m_youtube) return kYoutubeBits[std::clamp(m_size, 0, int(std::size(kYoutubeBits)) - 1)][fps() > 31];
    const QSize p = pixels(shape, m_size);
    // Bits for each pixel shown. H.264 needs about half as much again for the same picture.
    // ProRes always takes about this much, whatever is in the picture.
    if (codec() == VideoCodec::ProRes) return int64_t(double(p.width()) * p.height() * fps() * 3.55);
    constexpr double kBits[] = {0.10, 0.20, 0.32};
    // Neighbouring frames differ less at high rates, so twice the frames need fewer than twice the bits.
    const double frames = std::pow(std::max(1.0, fps()) / 30, 0.75) * 30;
    const double bits = double(p.width()) * p.height() * frames * kBits[std::clamp(m_quality, 0, 2)] * (codec() == VideoCodec::H264 ? 1.5 : 1);
    return int64_t(std::clamp(bits, 4e6, 200e6));
}

double Exporter::megabytes() const {
    // For another editor, each section has up to a second more at both ends.
    double sum = 0;
    for (const QString& shape : m_shapes) sum += (seconds() + (m_handoff ? 2 * m_subject.sections : 0)) * (double(bitRate(shape)) + (!sound() ? 0 : codec() == VideoCodec::ProRes ? 1536e3 : m_youtube ? 384e3 : 256e3)) / 8e6;
    return sum;
}

bool Exporter::promised(const QUrl& file) const {
    return std::any_of(m_queue.begin(), m_queue.end(), [&](const Job& j) {
        return (j.state == State::Waiting || j.state == State::Running) && j.file.toLocalFile().compare(file.toLocalFile(), Qt::CaseInsensitive) == 0;
    });
}

QString Exporter::folder() const {
    for (const QString& f : {m_folder, QStandardPaths::writableLocation(QStandardPaths::MoviesLocation)})
        if (!f.isEmpty() && QDir(f).exists()) return f;
    return QDir::homePath();
}

QUrl Exporter::suggestedFile() const {
    return QUrl::fromLocalFile(unused(folder() + '/' + m_subject.name + tr(" reframed"), suffix(), [this](const QUrl& f) { return promised(f); }));
}

QVariantList Exporter::filesFor(const QUrl& file) const {
    QVariantList out;
    const QFileInfo info(file.toLocalFile());
    const QString base = info.path() + '/' + info.completeBaseName();
    if (m_handoff) {
        const QString name = unused(info.path() + '/' + m_subject.name + tr(" for editing"), {}, [this](const QUrl& f) { return promised(f); });
        return {QVariantMap{{"file", QUrl::fromLocalFile(name)}, {"name", QFileInfo(name).fileName()}, {"detail", detailOf(m_subject.shape)}, {"shape", m_subject.shape}}};
    }
    for (const QString& shape : m_shapes) {
        // The person chose the name of a single file, and has been asked about writing over one that is there.
        QString name = info.filePath();
        if (m_shapes.size() > 1) name = unused(base + ' ' + QString(shape).replace(':', 'x'), suffix(), [this](const QUrl& f) { return promised(f); });
        else if (promised(file)) name = unused(base, suffix(), [this](const QUrl& f) { return promised(f); });
        out << QVariantMap{{"file", QUrl::fromLocalFile(name)}, {"name", QFileInfo(name).fileName()}, {"detail", detailOf(shape)}, {"shape", shape}};
    }
    return out;
}

QString Exporter::detailOf(const QString& shape) const {
    const QSize p = pixels(shape, m_size);
    const char* formats[] = {"H.265", "H.264", "H.265 10-bit", "ProRes 422 HQ"};
    return tr("%1 × %2, %3 fps, %4").arg(p.width()).arg(p.height()).arg(QString::number(fps(), 'g', 4)).arg(QString::fromLatin1(formats[format()]));
}

double Exporter::freeMegabytes(const QUrl& file) const {
    const QStorageInfo disk(QFileInfo(file.toLocalFile()).absolutePath());
    return disk.isValid() && disk.isReady() ? double(disk.bytesAvailable()) / 1e6 : -1;
}

QVariantList Exporter::queue() const {
    static const char* const kStates[] = {"waiting", "running", "done", "failed", "stopped"};
    QVariantList out;
    for (const Job& j : m_queue) {
        const QFileInfo f(j.file.toLocalFile());
        out << QVariantMap{{"name", j.name}, {"folder", QDir::toNativeSeparators(f.path())}, {"detail", j.detail},
                           {"state", QString::fromLatin1(kStates[int(j.state)])}, {"problem", j.problem}, {"file", j.file}};
    }
    return out;
}

int Exporter::waiting() const { return int(std::count_if(m_queue.begin(), m_queue.end(), [](const Job& j) { return j.state == State::Waiting; })); }

ExportSettings Exporter::settingsFor(const QString& shape) const {
    ExportSettings s;
    if (!m_handoff) {
        if (m_parts) s.parts = m_parts(shape);
        if (m_overlays) s.overlays = m_overlays(shape);
    }
    if (m_music) s.music = m_music(s.warning);
    const QSize p = pixels(shape, m_size);
    s.width = p.width();
    s.height = p.height();
    s.fps = fps();
    s.codec = codec();
    s.bitRate = bitRate(shape);
    s.sound = sound();
    s.web = m_youtube;
    s.sphere = shape == kSphere;
    s.encoder = m_forcedEncoder;
    return s;
}

void Exporter::add(const QUrl& file) {
    if (!ready()) return;
    for (const QVariant& one : filesFor(file)) {
        ExportSettings s = settingsFor(one.toMap()["shape"].toString());
        s.output = toPath(one.toMap()["file"].toUrl());
        Job job;
        job.id = ++m_lastId;
        job.name = one.toMap()["name"].toString();
        ExportTask task;
        if (m_handoff && m_makeHandoff) {
            s.music = {};  // it goes along as files
            const std::string warning = std::exchange(s.warning, {});
            task = m_makeHandoff(s, one.toMap()["file"].toUrl().toLocalFile());
            if (!task.steps.empty()) task.steps.front().warning = warning;
        } else task.steps.push_back(std::move(s));
        job.task = std::make_shared<const ExportTask>(std::move(task));
        job.file = one.toMap()["file"].toUrl();
        job.detail = one.toMap()["detail"].toString();
        m_queue.push_back(std::move(job));
    }
    emit queueChanged();
}

QUrl Exporter::addYoutube(const QUrl& place, const QString& name, const std::function<void(ExportTask&)>& dress) {
    if (!ready() || !m_youtube) return {};
    const QUrl folder = QUrl::fromLocalFile(unused(place.toLocalFile() + '/' + name, {}, [this](const QUrl& f) { return promised(f); }));
    const QString shape = m_shapes.first();
    ExportTask task;
    task.folder = toPath(folder);
    task.steps.push_back(settingsFor(shape));
    task.steps.front().output = task.folder / std::filesystem::path((name + suffix()).toStdU16String());
    dress(task);
    Job job;
    job.id = ++m_lastId;
    job.task = std::make_shared<const ExportTask>(std::move(task));
    job.file = folder;
    job.name = QFileInfo(folder.toLocalFile()).fileName();
    job.detail = detailOf(shape);
    m_queue.push_back(std::move(job));
    emit queueChanged();
    start();
    return folder;
}

void Exporter::start() {
    m_going = true;
    next();
}

void Exporter::next() {
    if (m_running) return;
    const auto job = std::find_if(m_queue.begin(), m_queue.end(), [](const Job& j) { return j.state == State::Waiting; });
    if (job == m_queue.end()) {
        m_going = false;
        return;
    }
    job->state = State::Running;
    m_current = job->id;
    m_cancel = m_forget = false;
    m_running = true;
    m_progress = 0;
    m_secondsLeft = -1;
    m_encoder.clear();
    m_error.clear();
    m_warning.clear();
    m_result.clear();
    m_elapsed.start();
    emit queueChanged();
    emit runningChanged();
    emit progressChanged();
    m_thread = std::thread([this, task = job->task] {
        QElapsedTimer sinceReport;
        const auto progress = [&](int64_t done, int64_t total, const std::string& encoder) {
            if (sinceReport.isValid() && sinceReport.elapsed() < 100 && done < total) return;
            sinceReport.start();
            QMetaObject::invokeMethod(this, [=, this, name = QString::fromStdString(encoder)] { onProgress(done, total, name); },
                                      Qt::QueuedConnection);
        };
        const ExportResult r = runTask(*task, m_surface.get(), m_cancel, progress);
        QMetaObject::invokeMethod(this, [this, r] { onFinished(r); }, Qt::QueuedConnection);
    });
}

void Exporter::cancel() {
    m_going = false;
    m_cancel = true;
}

void Exporter::remove(int index) {
    if (index < 0 || index >= int(m_queue.size())) return;
    if (m_queue[size_t(index)].state == State::Running) {
        m_cancel = m_forget = true;
        return;
    }
    m_queue.erase(m_queue.begin() + index);
    emit queueChanged();
}

void Exporter::again(int index) {
    if (index < 0 || index >= int(m_queue.size())) return;
    Job& job = m_queue[size_t(index)];
    if (job.state != State::Failed && job.state != State::Stopped) return;
    job.state = State::Waiting;
    job.problem.clear();
    emit queueChanged();
}

void Exporter::clearFinished() {
    std::erase_if(m_queue, [](const Job& j) { return j.state != State::Waiting && j.state != State::Running; });
    emit queueChanged();
}

void Exporter::giveUp() {
    std::erase_if(m_queue, [](const Job& j) { return j.state == State::Waiting; });
    emit queueChanged();
    cancel();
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
    const auto job = std::find_if(m_queue.begin(), m_queue.end(), [this](const Job& j) { return j.id == m_current; });
    if (job != m_queue.end()) {
        job->state = r.ok ? State::Done : r.cancelled ? State::Stopped : State::Failed;
        job->problem = r.ok ? m_warning : m_error;
        if (r.ok) {
            job->file = m_result;
            job->name = QFileInfo(m_result.toLocalFile()).fileName();
            job->task.reset();  // it may hold on to a lot
        }
        if (m_forget && !r.ok) m_queue.erase(job);
    }
    emit queueChanged();
    emit runningChanged();
    emit finished(r.ok);
    if (m_going) next();
}

}  // namespace e360
