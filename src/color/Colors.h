// The colour settings as the window sees them. They live in the project as "color.…" settings, so they are saved and
// undone with everything else; this turns them into one table and hands that to the preview, where export finds it.
#pragma once

#include "color/Look.h"

#include <QObject>
#include <QThreadPool>
#include <QUrl>
#include <QVariant>
#include <map>

namespace e360 {

class Player;
class Project;

class Colors : public QObject {
    Q_OBJECT
    // Mention this in a binding that calls value(), so that it follows every change.
    Q_PROPERTY(int version READ version NOTIFY changed)
    Q_PROPERTY(QVariantList filters READ filters CONSTANT)  // id and name of each
    Q_PROPERTY(QString lut READ lut NOTIFY changed)          // the file's name, empty for none
    Q_PROPERTY(QString lutProblem READ lutProblem NOTIFY changed)
    Q_PROPERTY(bool matching READ matching NOTIFY matchChanged)
    Q_PROPERTY(QString matchedTo READ matchedTo NOTIFY changed)  // the other clip's name, empty for none
    Q_PROPERTY(QString matchProblem READ matchProblem NOTIFY matchChanged)
    Q_PROPERTY(bool fromLog READ fromLog WRITE setFromLog NOTIFY changed)
    Q_PROPERTY(bool any READ any NOTIFY changed)  // something differs from the clip's own colours

public:
    Colors(Player* player, Project* project, QObject* parent = nullptr);
    ~Colors() override;

    int version() const { return m_version; }
    QVariantList filters() const;
    // Numbers: exposure (stops); contrast, highlights, shadows, temperature, tint, saturation (-1 to 1);
    // lutAmount, matchAmount, filterAmount (0 to 1). And one word: filter.
    Q_INVOKABLE QVariant value(const QString& name) const;
    Q_INVOKABLE void set(const QString& name, const QVariant& value);
    Q_INVOKABLE void reset();

    QString lut() const;
    QString lutProblem() const { return m_lutProblem; }
    Q_INVOKABLE void chooseLut(const QUrl& file);
    Q_INVOKABLE void clearLut();

    // Measures the view on screen and the other clip or picture, off this thread, then stores what it found.
    Q_INVOKABLE void matchTo(const QUrl& file);
    Q_INVOKABLE void clearMatch();
    bool matching() const { return m_matching; }
    QString matchedTo() const;
    QString matchProblem() const { return m_matchProblem; }

    bool fromLog() const { return m_look.fromLog; }
    void setFromLog(bool on);
    bool any() const { return m_cube != nullptr; }
    const LookSettings& look() const { return m_look; }
    // What a section's settings come to, for export.
    LookSettings lookOf(const QVariantMap& settings, bool filmedInLog);

signals:
    void changed();
    void matchChanged();

private:
    struct Lut {
        std::shared_ptr<const Cube> cube;
        QString problem;
    };
    const Lut& lutFor(const QString& file);  // read once: playing from one section into the next must not wait for it
    void update();
    void showOnView();

    Player* m_player;
    Project* m_project;
    LookSettings m_look;
    std::shared_ptr<const Cube> m_cube;
    std::map<QString, Lut> m_luts;
    QString m_lutFile, m_lutProblem, m_matchProblem;
    int m_version = 0, m_job = 0;
    bool m_matching = false;
    QThreadPool m_pool;
};

}  // namespace e360
