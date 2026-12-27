// The thumbnail as the window sees it: the moment, the angle, the words and the file. The thumbnail itself is part of the
// project (see Thumbnail); this draws it, on a thread of its own.
#pragma once

#include "project/Project.h"
#include "thumbnail/FrameScore.h"
#include "thumbnail/StillPainter.h"

#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

namespace e360 {

class ThumbnailMaker : public QObject {
    Q_OBJECT
    // Draws only while this is set, and lets go of the clip and the graphics card when it no longer is.
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY changed)
    Q_PROPERTY(QImage picture READ picture NOTIFY pictureChanged)
    Q_PROPERTY(QString error READ error NOTIFY pictureChanged)
    Q_PROPERTY(double time READ time WRITE setTime NOTIFY changed)  // on the timeline
    Q_PROPERTY(bool canTurn READ canTurn NOTIFY changed)            // the clip is a 360 one
    Q_PROPERTY(bool turned READ turned NOTIFY changed)              // not the view the video has at that moment
    // Each has what e360::titleLooks gives.
    Q_PROPERTY(QVariantList words READ words NOTIFY changed)
    Q_PROPERTY(int chosen READ chosen WRITE setChosen NOTIFY changed)  // the words whose settings show, or -1
    Q_PROPERTY(double pop READ pop WRITE setPop NOTIFY changed)
    Q_PROPERTY(int version READ version NOTIFY changed)  // mention it in a binding that calls effect()
    // Moments that would do well, best first. Each has: time, picture.
    Q_PROPERTY(QVariantList suggestions READ suggestions NOTIFY suggestionsChanged)
    Q_PROPERTY(double searched READ searched NOTIFY suggestionsChanged)  // 0 to 1; 1 when it is done
    // Looks to start from. Each has: name, own (made by the person).
    Q_PROPERTY(QVariantList styles READ styles NOTIFY stylesChanged)
    Q_PROPERTY(bool saving READ saving NOTIFY savedChanged)
    Q_PROPERTY(QUrl saved READ saved NOTIFY savedChanged)  // the finished file, until something changes
    Q_PROPERTY(QString saveProblem READ saveProblem NOTIFY savedChanged)

public:
    static constexpr QSize kShown{1280, 720}, kSaved{3840, 2160}, kSmall{320, 180};
    static constexpr double kAspect = 16.0 / 9;
    static constexpr qint64 kLargestFile = 50'000'000;  // what YouTube takes, in bytes

    explicit ThumbnailMaker(Project* project, QObject* parent = nullptr);
    ~ThumbnailMaker() override;
    // Gives a section with its looks, with its colours stronger by `pop`.
    void setPart(std::function<ExportPart(int section, double pop)> part) { m_part = std::move(part); }
    // How a section's settings frame the video in a thumbnail's shape.
    void setFraming(std::function<Framing(const QVariantMap& settings)> framing) { m_framing = std::move(framing); }

    bool active() const { return m_active; }
    void setActive(bool on) { on ? wake(true) : sleep(); }
    QImage picture() const { return m_picture; }
    QString error() const { return m_error; }
    double time() const;
    void setTime(double seconds);
    bool canTurn() const;
    bool turned() const;
    QVariantList words() const;
    int chosen() const { return m_chosen; }
    void setChosen(int index);
    double pop() const { return now().pop; }
    void setPop(double v);
    int version() const { return m_version; }
    QVariantList suggestions() const { return m_suggestions; }
    double searched() const { return m_searched; }
    QVariantList styles() const;
    bool saving() const { return m_saving; }
    QUrl saved() const { return m_saved; }
    QString saveProblem() const { return m_saveProblem; }

    const Thumbnail& now() const;
    // The one the person made, ready to draw at its full size. Nothing when there is none, or its moment has gone.
    std::optional<Still> finished() const;
    // Draws one into a file, on the painter's thread. Returns what went wrong.
    static QString write(StillPainter& painter, Still& still, const QString& file);
    // Shows it without looking for good moments, for as long as `active` is on.
    Q_INVOKABLE void show() { wake(false); }

    Q_INVOKABLE void step(int frames);
    Q_INVOKABLE void turn(double dx, double dy);  // a drag, in parts of the picture's height
    Q_INVOKABLE void zoom(double factor);         // more than 1 shows more around it
    Q_INVOKABLE void resetView();                 // to the view the video has at that moment
    Q_INVOKABLE void addWords();
    Q_INVOKABLE void removeWords(int index);
    Q_INVOKABLE void setWords(int index, const QVariantMap& values);  // only the ones that are named
    Q_INVOKABLE double effect(const QString& name) const;
    Q_INVOKABLE void setEffect(const QString& name, double amount);
    Q_INVOKABLE void useStyle(int index);
    Q_INVOKABLE void saveStyle(const QString& name);  // one of the same name is replaced
    Q_INVOKABLE void removeStyle(int index);
    Q_INVOKABLE QUrl suggestedFile() const;           // an unused name in the Pictures folder
    Q_INVOKABLE void save(const QUrl& file);          // .jpg or .png

signals:
    void changed();
    void pictureChanged();
    void suggestionsChanged();
    void stylesChanged();
    void savedChanged();

private:
    struct Style {
        QString name;
        std::vector<Title> words;
        EffectSettings effects;
        double pop = 0;
        bool own = false;
    };
    struct Order {
        Still still;
        QString file;  // to save it in
    };
    static std::vector<Style> builtInStyles();
    std::vector<Style> allStyles() const;
    void storeStyles(const std::vector<Style>& styles);

    int sectionOf(const Thumbnail& t) const;  // the one with that moment, or -1
    std::pair<int, double> place(double seconds) const;  // section and clip time of a moment of the timeline
    CameraPose videoView(int section, double clipTime) const;
    void edit(const QString& name, const std::function<void(Thumbnail&)>& change);
    void refresh();
    void wake(bool search);
    void sleep();
    Still still(QSize size) const;
    void look();   // for suggestions
    void run();    // the thread
    void give(std::function<void()> result) { QMetaObject::invokeMethod(this, std::move(result), Qt::QueuedConnection); }

    Project* m_project;
    std::function<ExportPart(int, double)> m_part;
    std::function<Framing(const QVariantMap&)> m_framing;
    Thumbnail m_draft;  // what is shown until the person changes something
    bool m_active = false;
    int m_chosen = -1, m_version = 0;
    QImage m_picture;
    QString m_error;
    QVariantList m_suggestions;
    double m_searched = 0;
    bool m_saving = false;
    QUrl m_saved;
    QString m_saveProblem;
    std::vector<FrameLooks> m_looks;
    std::vector<double> m_moments;
    std::vector<QImage> m_small;

    std::unique_ptr<QOffscreenSurface> m_surface;
    std::mutex m_mutex;
    std::condition_variable m_wake;
    bool m_quit = false, m_awake = false;
    std::optional<Order> m_toShow, m_toSave;
    struct Look { Still still; double start; Speed speed; double end; double at; };  // to turn clip time into timeline time
    std::deque<Look> m_toLook;
    int m_search = 0;  // counts the searches, to drop late answers
    std::thread m_thread;  // last, so the rest exists before it starts
};

}  // namespace e360
