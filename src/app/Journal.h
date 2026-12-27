// Writes down what happens in each run of the program, on this computer only, so that a fault can be explained afterwards:
// messages, what was opened and exported, and, when the program crashes, where. The person can save it all as one text file.
#pragma once

#include <QObject>
#include <QString>
#include <QUrl>

namespace e360 {

class Journal : public QObject {
    Q_OBJECT
    // The run before this one crashed, and the person has not been told yet.
    Q_PROPERTY(bool crashed READ crashed NOTIFY changed)

public:
    explicit Journal(QObject* parent = nullptr);
    ~Journal() override;  // the ordinary way to end a run

    // From here on this run is written to a new file in `folder`, which keeps the last few. `about` is its first line.
    void start(const QString& folder, const QString& about);
    static void note(const QString& line);  // from any thread; does nothing before start()

    bool crashed() const { return !m_crashed.isEmpty(); }
    Q_INVOKABLE void told();
    Q_INVOKABLE QUrl suggestedFile() const;
    // All runs there are, the newest first. Leaves out the name of the person's own folder and what follows a web address.
    QString report() const;
    Q_INVOKABLE bool save(const QUrl& file) const;

signals:
    void changed();

private:
    QStringList runs() const;  // the names of the files, oldest first
    QString m_folder, m_crashed;
};

}  // namespace e360
