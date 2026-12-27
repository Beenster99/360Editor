// The colour settings as the window sees them. They live in the project as "color.…" settings, so they are saved and
// undone with everything else; this turns them into one table and hands that to the preview, where export finds it.
#pragma once

#include "color/Look.h"

#include <QImage>
#include <QObject>
#include <QThreadPool>
#include <QUrl>
#include <QVariant>
#include <atomic>
#include <map>

namespace e360 {

class Player;
class Project;
struct Section;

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
    Q_PROPERTY(QVariantList profiles READ profiles CONSTANT)  // id and name of each
    Q_PROPERTY(QString profile READ profile WRITE setProfile NOTIFY changed)  // the id of the one in use
    Q_PROPERTY(bool profileFound READ profileFound NOTIFY changed)  // the clip itself says it is not normal colour
    // Evening out: every clip of the project made to look like one of them.
    // Each clip has: name, picture (with its colours as they are now), matchedTo, strength (0 to 1), problem.
    Q_PROPERTY(QVariantList clips READ clips NOTIFY clipsChanged)
    Q_PROPERTY(int clipCount READ clipCount NOTIFY clipsChanged)
    Q_PROPERTY(int reference READ reference WRITE setReference NOTIFY clipsChanged)  // the clip the others follow
    Q_PROPERTY(bool referenceGraded READ referenceGraded NOTIFY clipsChanged)        // it has a filter, a LUT or adjustments
    Q_PROPERTY(bool evening READ evening NOTIFY clipsChanged)
    Q_PROPERTY(int evened READ evened NOTIFY clipsChanged)  // clips looked at so far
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

    QVariantList clips() const;
    int clipCount() const;
    int reference() const;
    void setReference(int clip);
    bool referenceGraded() const;
    bool evening() const { return m_evening; }
    int evened() const { return m_evened; }
    // Looks at a few moments of every clip, off this thread, then matches all to the reference as one change.
    // With `grade`, they also get its filter, LUT and adjustments.
    Q_INVOKABLE void evenOut(bool grade);
    Q_INVOKABLE void stopEvening();
    Q_INVOKABLE void setStrength(int clip, double strength);
    Q_INVOKABLE void removeMatch(int clip);
    Q_INVOKABLE void removeAllMatches();  // those between clips of this project

    QVariantList profiles() const;
    QString profile() const;
    void setProfile(const QString& id);
    bool profileFound() const;
    bool any() const { return m_cube != nullptr; }
    const LookSettings& look() const { return m_look; }
    // What a section's settings come to, for export.
    LookSettings lookOf(const QVariantMap& settings, const Filmed& filmed);

signals:
    void changed();
    void matchChanged();
    void clipsChanged();

private:
    struct Lut {
        std::shared_ptr<const Cube> cube;
        QString problem;
    };
    const Lut& lutFor(const QString& file);  // read once: playing from one section into the next must not wait for it
    void update();
    const Section& chosen(int clip) const;  // what stands for the clip: its first section, or itself while it has none
    bool ofProject(const QVariantMap& settings) const;  // is matched to a clip of this project
    void finishEvening(const std::map<QString, ColorStats>& from, const std::optional<ColorStats>& to, const QString& reference, bool grade);
    void showOnView();

    Player* m_player;
    Project* m_project;
    LookSettings m_look;
    std::shared_ptr<const Cube> m_cube;
    std::map<QString, Lut> m_luts;
    QString m_lutFile, m_lutProblem, m_matchProblem;
    int m_version = 0, m_job = 0;
    bool m_matching = false;
    QString m_reference;  // a clip's path; empty until one is chosen
    std::map<QString, QString> m_unread;  // clips that could not be looked at, and why
    std::shared_ptr<std::atomic<bool>> m_stop;
    bool m_evening = false;
    int m_evened = 0;
    struct Small {
        QString plain, picture;
        LookSettings look;
    };
    mutable std::map<QString, Small> m_small;  // the pictures in `clips`, by path
    QThreadPool m_pool;
};

}  // namespace e360
