// The settings of the program itself, which hold for every project on this computer. This only keeps them; Session hands
// them to the parts they are for. Accounts and their keys are not here: see src/keys.
#pragma once

#include <QObject>
#include <QStringList>
#include <QUrl>
#include <QVariantList>

namespace e360 {

class AppSettings : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool openLast READ openLast WRITE setOpenLast NOTIFY changed)  // carry on with the last project at the start
    // How new exports start: the index of a format and a quality of Exporter.
    Q_PROPERTY(int format READ format WRITE setFormat NOTIFY changed)
    Q_PROPERTY(int quality READ quality WRITE setQuality NOTIFY changed)
    // What a new project starts with.
    Q_PROPERTY(QString shape READ shape WRITE setShape NOTIFY changed)
    Q_PROPERTY(int lines READ lines WRITE setLines NOTIFY changed)
    Q_PROPERTY(double fps READ fps WRITE setFps NOTIFY changed)
    Q_PROPERTY(bool steady READ steady WRITE setSteady NOTIFY changed)
    Q_PROPERTY(bool level READ level WRITE setLevel NOTIFY changed)
    // Memory for pictures that wait to be played, in megabytes, and how many other clips stay open.
    Q_PROPERTY(int playMemory READ playMemory WRITE setPlayMemory NOTIFY changed)
    Q_PROPERTY(int keepOpen READ keepOpen WRITE setKeepOpen NOTIFY changed)
    Q_PROPERTY(int graphics READ graphics WRITE setGraphics NOTIFY changed)  // see Graphics
    // Each has: id, name, about, path (for display), url, chosen (by the person), missing (chosen, but not there now), there.
    Q_PROPERTY(QVariantList folders READ folders NOTIFY changed)
    Q_PROPERTY(QUrl dataFolder READ dataFolder CONSTANT)  // of the program itself
    // How the panels of the window lie, and the layouts with a name. JSON that only Workspace.qml reads. Not part of reset().
    Q_PROPERTY(QString panels READ panels CONSTANT)
    Q_PROPERTY(QString panelLayouts READ panelLayouts CONSTANT)
    // The sliders' ends.
    Q_PROPERTY(int leastMemory READ leastMemory CONSTANT)
    Q_PROPERTY(int mostMemory READ mostMemory CONSTANT)
    Q_PROPERTY(int mostOpen READ mostOpen CONSTANT)

public:
    enum Graphics { Everything, VideoOnly, AsLittleAsPossible };
    static constexpr int kPlayMemory = 750, kLeastMemory = 250, kMostMemory = 4000, kKeepOpen = 1, kMostOpen = 4;

    explicit AppSettings(QObject* parent = nullptr);

    bool openLast() const { return m_now.openLast; }
    void setOpenLast(bool v) { set(&Values::openLast, v); }
    int format() const { return m_now.format; }
    void setFormat(int v) { set(&Values::format, v); }
    int quality() const { return m_now.quality; }
    void setQuality(int v) { set(&Values::quality, v); }
    QString shape() const { return m_now.shape; }
    void setShape(const QString& v) { set(&Values::shape, v); }
    int lines() const { return m_now.lines; }
    void setLines(int v) { set(&Values::lines, v); }
    double fps() const { return m_now.fps; }
    void setFps(double v) { set(&Values::fps, v); }
    bool steady() const { return m_now.steady; }
    void setSteady(bool v) { set(&Values::steady, v); }
    bool level() const { return m_now.level; }
    void setLevel(bool v) { set(&Values::level, v); }
    int playMemory() const { return m_now.playMemory; }
    void setPlayMemory(int v) { set(&Values::playMemory, v); }
    int leastMemory() const { return kLeastMemory; }
    int mostMemory() const { return kMostMemory; }
    int mostOpen() const { return kMostOpen; }
    int keepOpen() const { return m_now.keepOpen; }
    void setKeepOpen(int v) { set(&Values::keepOpen, v); }
    int graphics() const { return m_now.graphics; }
    void setGraphics(int v) { set(&Values::graphics, v); }

    QVariantList folders() const;
    // Where something goes: "projects", "videos", "photos", "voice", or where to look first for "footage". The folder that was
    // chosen, or the usual one while that isn't there, for example on a drive that is not connected.
    Q_INVOKABLE QString folder(const QString& id) const;
    // The one that was chosen, there or not, or nothing. For those who look for themselves at the moment they need it.
    Q_INVOKABLE QString wanted(const QString& id) const { return m_now.chosen.value(id).toString(); }
    QUrl dataFolder() const;
    Q_INVOKABLE void setFolder(const QString& id, const QUrl& folder);
    Q_INVOKABLE void usualFolder(const QString& id) { setFolder(id, {}); }
    Q_INVOKABLE void reset();  // everything here as it was in a new installation
    QString panels() const;
    QString panelLayouts() const;
    Q_INVOKABLE void keepPanels(const QString& now, const QString& layouts);

signals:
    void changed();

private:
    struct Values {
        bool openLast = false;
        int format = 0, quality = 1;
        QString shape = "16:9";
        int lines = 2160;
        double fps = 0;
        bool steady = true, level = true;
        int playMemory = kPlayMemory, keepOpen = kKeepOpen, graphics = Everything;
        QVariantMap chosen;  // folders, by id
        bool operator==(const Values&) const = default;
    };
    template <class T> void set(T Values::*what, const T& v) {
        Values next = m_now;
        next.*what = v;
        take(next);
    }
    static Values sound(Values v);  // whatever was written by hand or by another version, within what is possible
    void take(const Values& next);

    Values m_now;
};

}  // namespace e360
