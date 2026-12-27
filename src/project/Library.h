// What is known about each clip of the project without playing it: how long it is, and a small picture of it.
// Files are read on another thread, one at a time.
#pragma once

#include "media/ClipReader.h"

#include <QImage>
#include <QObject>
#include <QString>
#include <QThreadPool>
#include <map>
#include <optional>

namespace e360 {

struct ClipFacts {
    bool known = false;
    QString error;  // why it can't be opened, fit to show a person
    double duration = 0, fps = 0;
    int width = 0, height = 0;
    int64_t pixels = 0;                 // of one moment, over both lenses
    bool is360 = false, hasAudio = false;
    Filmed filmed;
    std::optional<double> stamp;  // see ClipInfo
    std::optional<CameraModel> camera;  // set when the clip may have motion data
    QString picture;                    // an image as a data: address, empty until there is one
    bool usable() const { return known && error.isEmpty(); }
};

class Library : public QObject {
    Q_OBJECT

public:
    explicit Library(QObject* parent = nullptr);
    ~Library() override;

    // Not known yet for a clip that nobody asked about.
    const ClipFacts& facts(const QString& clip) const;
    // Finds out about these clips and forgets all others.
    void keep(const QStringList& clips);
    void forget(const QString& clip) { m_facts.erase(clip); }  // to be read anew at the next keep()

signals:
    void changed();

private:
    void read(const QString& clip);
    std::map<QString, ClipFacts> m_facts;
    QThreadPool m_pool;
};

}  // namespace e360
