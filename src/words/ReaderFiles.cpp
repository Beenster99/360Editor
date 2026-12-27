#include "words/ReaderFiles.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QNetworkReply>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QThread>

namespace e360 {
namespace {

// NVIDIA's Parakeet TDT 0.6B v2 (CC BY 4.0) as converted by the sherpa-onnx project, at one fixed version.
const char* const kFrom = "https://huggingface.co/csukuangfj/sherpa-onnx-nemo-parakeet-tdt-0.6b-v2-int8/resolve/c71fb9dd741f3f98f5149db796c59affd29341f3/";
std::vector<ReaderFiles::File> parakeet() {
    return {{"encoder.int8.onnx", 652282309, "928beda4b0aeebed5f577a60d7047a798228073fc3d32782ed3e7526f5760353"},
            {"decoder.int8.onnx", 7257753, "4d097bae3bac5c96018d5293ba39f1b657296102b142affda40378f38b020f41"},
            {"joiner.int8.onnx", 1739080, "77a29f3e5ac7d37074e0af465391b80f314015d5b97f0f90c6c7767f1d56f428"},
            {"tokens.txt", 9384, "ec182b70dd42113aff6c5372c75cac58c952443eb22322f57bbd7f53977d497d"}};
}
QString usualFolder() {
    if (const QString chosen = qEnvironmentVariable("E360_WORDS_DIR"); !chosen.isEmpty()) return chosen;
    if (const QString beside = QCoreApplication::applicationDirPath() + "/speech"; QDir(beside).exists()) return beside;
    return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/speech-parakeet-v2";
}

constexpr int kPatienceMs = 30000;
constexpr qint64 kSpare = 200'000'000;  // bytes to leave free on the disk

}  // namespace

ReaderFiles::ReaderFiles(QObject* parent) : ReaderFiles(parakeet(), QUrl(kFrom), usualFolder(), parent) {}

ReaderFiles::ReaderFiles(std::vector<File> files, const QUrl& from, const QString& folder, QObject* parent)
    : QObject(parent), m_files(std::move(files)), m_from(from), m_folder(folder) {
    m_ready = allIn(m_folder);
}

ReaderFiles::~ReaderFiles() {
    if (m_reply) {
        m_reply->disconnect(this);
        m_reply->abort();
    }
}

bool ReaderFiles::allIn(const QString& folder) const {
    return std::all_of(m_files.begin(), m_files.end(), [&](const File& f) { return QFileInfo(folder, f.name).size() == f.size; });
}

qint64 ReaderFiles::whole() const {
    qint64 sum = 0;
    for (const File& f : m_files) sum += f.size;
    return sum;
}

double ReaderFiles::progress() const {
    qint64 done = 0;
    for (size_t i = 0; i < m_next && i < m_files.size(); ++i) done += m_files[i].size;
    if (m_part.isOpen()) done += m_part.size();
    return double(done) / double(std::max<qint64>(1, whole()));
}

void ReaderFiles::fetch() {
    if (m_fetching || m_ready) return;
    m_problem.clear();
    m_fetching = true;
    ++m_try;
    m_next = 0;
    emit changed();
    if (!QDir().mkpath(m_folder)) return end(tr("The folder %1 can't be made.").arg(QDir::toNativeSeparators(m_folder)));
    qint64 missing = 0;
    for (const File& f : m_files)
        if (QFileInfo(m_folder, f.name).size() != f.size) missing += f.size - QFileInfo(m_folder, f.name + ".part").size();
    if (const QStorageInfo disk(m_folder); disk.isValid() && disk.bytesAvailable() < missing + kSpare)
        return end(tr("There is not enough room on the disk. It needs %1 MB in %2.").arg((missing + kSpare) / 1000000).arg(QDir::toNativeSeparators(m_folder)));
    fetchNext();
}

void ReaderFiles::fetchNext() {
    while (m_next < m_files.size() && QFileInfo(m_folder, m_files[m_next].name).size() == m_files[m_next].size) ++m_next;
    if (m_next == m_files.size()) {
        m_ready = true;
        return end({});
    }
    const File& f = m_files[m_next];
    m_part.setFileName(m_folder + '/' + f.name + ".part");
    if (!m_part.open(QIODevice::ReadWrite)) return end(tr("The files can't be written: %1").arg(m_part.errorString()));
    if (m_part.size() >= f.size) m_part.resize(0);
    m_part.seek(m_part.size());
    QNetworkRequest request(m_from.resolved(QUrl(f.name)));
    request.setTransferTimeout(kPatienceMs);
    request.setHeader(QNetworkRequest::UserAgentHeader, "360Editor");
    if (m_part.size() > 0) request.setRawHeader("Range", "bytes=" + QByteArray::number(m_part.size()) + '-');
    m_reply = m_net.get(request);
    m_reply->setReadBufferSize(8 << 20);
    connect(m_reply, &QNetworkReply::metaDataChanged, this, [this] {
        // A server that can't carry on sends the file from its start.
        if (m_reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 200 && m_part.size() > 0) {
            m_part.resize(0);
            m_part.seek(0);
        }
    });
    connect(m_reply, &QNetworkReply::readyRead, this, &ReaderFiles::take);
    connect(m_reply, &QNetworkReply::finished, this, &ReaderFiles::onArrived);
}

void ReaderFiles::take() {
    const int status = m_reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (status != 200 && status != 206) return;  // a page that says what is wrong
    const QByteArray bytes = m_reply->readAll();
    if (m_part.write(bytes) != bytes.size()) {
        m_problem = tr("The files can't be written: %1").arg(m_part.errorString());
        m_reply->abort();
        return;
    }
    emit progressChanged();
}

void ReaderFiles::onArrived() {
    QNetworkReply* reply = m_reply;
    if (reply->error() == QNetworkReply::NoError) take();
    reply->deleteLater();
    m_reply.clear();
    if (!m_fetching) {  // stopped
        m_part.close();
        return;
    }
    if (!m_problem.isEmpty()) return end(m_problem);
    m_part.flush();
    if (reply->error() != QNetworkReply::NoError) {
        // What it asked to carry on with is no use to the server.
        if (reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 416) m_part.resize(0);
        return end(tr("The download stopped: %1. Try again and it carries on from here.").arg(reply->errorString()));
    }
    const File f = m_files[m_next];
    const QString part = m_part.fileName();
    if (m_part.size() != f.size) return onChecked(m_try, false);
    m_part.close();
    auto* check = QThread::create([this, part, f, of = m_try] {
        QFile file(part);
        QCryptographicHash hash(QCryptographicHash::Sha256);
        const bool right = file.open(QIODevice::ReadOnly) && hash.addData(&file) && hash.result().toHex() == f.sha256;
        QMetaObject::invokeMethod(this, [this, of, right] { onChecked(of, right); }, Qt::QueuedConnection);
    });
    connect(check, &QThread::finished, check, &QObject::deleteLater);
    connect(this, &QObject::destroyed, check, [check] { check->wait(); }, Qt::DirectConnection);
    check->start();
}

void ReaderFiles::onChecked(int of, bool right) {
    if (!m_fetching || of != m_try) return;
    m_part.close();
    const QString path = m_folder + '/' + m_files[m_next].name;
    if (!right) {
        QFile::remove(path + ".part");
        return end(tr("What arrived is damaged. Try again."));
    }
    QFile::remove(path);
    if (!QFile::rename(path + ".part", path)) return end(tr("The files can't be written: %1").arg(QDir::toNativeSeparators(path)));
    ++m_next;
    emit progressChanged();
    fetchNext();
}

void ReaderFiles::stop() {
    if (!m_fetching) return;
    m_fetching = false;
    if (m_reply) m_reply->abort();
    m_part.close();
    emit changed();
}

void ReaderFiles::end(const QString& problem) {
    m_part.close();
    m_problem = problem;
    m_fetching = false;
    emit changed();
    emit progressChanged();
}

}  // namespace e360
