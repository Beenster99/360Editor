// The files of the speech reader. They are too large to come with every version of the program, so it fetches them once,
// when the person asks for it. After that nothing here needs the internet.
#pragma once

#include <QFile>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <filesystem>
#include <vector>

class QNetworkReply;

namespace e360 {

class ReaderFiles : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool ready READ ready NOTIFY changed)
    Q_PROPERTY(bool fetching READ fetching NOTIFY changed)
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(QString problem READ problem NOTIFY changed)  // why the last try failed, or empty
    Q_PROPERTY(int megabytes READ megabytes CONSTANT)

public:
    struct File {
        QString name;
        qint64 size = 0;
        QByteArray sha256;  // in hexadecimal
    };
    // Those of Parakeet, kept in E360_WORDS_DIR, in `speech` beside the program, or in the program's data folder.
    explicit ReaderFiles(QObject* parent = nullptr);
    ReaderFiles(std::vector<File> files, const QUrl& from, const QString& folder, QObject* parent = nullptr);
    ~ReaderFiles() override;

    bool ready() const { return m_ready; }
    bool fetching() const { return m_fetching; }
    double progress() const;
    QString problem() const { return m_problem; }
    int megabytes() const { return int((whole() + 500000) / 1000000); }
    std::filesystem::path folder() const { return m_folder.toStdU16String(); }

    // Carries on where a broken download stopped.
    Q_INVOKABLE void fetch();
    Q_INVOKABLE void stop();

signals:
    void changed();
    void progressChanged();

private:
    bool allIn(const QString& folder) const;
    qint64 whole() const;
    void fetchNext();
    void take();        // what has arrived
    void onArrived();   // the end of one file, or of the connection
    void onChecked(int of, bool right);
    void end(const QString& problem);

    std::vector<File> m_files;
    QUrl m_from;
    QString m_folder, m_problem;
    QNetworkAccessManager m_net;
    QPointer<QNetworkReply> m_reply;
    QFile m_part;
    size_t m_next = 0;
    int m_try = 0;  // so that a check from before a stop doesn't count
    bool m_ready = false, m_fetching = false;
};

}  // namespace e360
