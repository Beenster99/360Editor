// Voice tracking, as the person sees it: listen to the clip, say who speaks and where they are, one person or two, and make the
// keyframes. Listening runs on its own thread. What was heard and chosen is kept in the section's settings, named speech.…
#pragma once

#include "project/Project.h"
#include "speech/Director.h"
#include "speech/Speakers.h"

#include <QHash>
#include <QObject>
#include <QVariantList>
#include <atomic>
#include <functional>
#include <optional>
#include <thread>

namespace e360 {

class VoiceSwitch : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool ready READ ready NOTIFY changed)  // a 360 clip whose motion data has been read
    Q_PROPERTY(bool running READ running NOTIFY changed)
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(bool failed READ failed NOTIFY changed)
    // About the section or clip at the playhead.
    Q_PROPERTY(bool heard READ heard NOTIFY changed)   // it has been listened to
    Q_PROPERTY(int count READ count NOTIFY changed)    // stretches of speech that count, within the trim
    Q_PROPERTY(double seconds READ seconds NOTIFY changed)
    // Every stretch of speech on the timeline. Each has: start, end (timeline), section, time (clip, its middle), who (1 or 2, 0 with
    // one person), off, mine.
    Q_PROPERTY(QVariantList stretches READ stretches NOTIFY changed)
    // sensitivity, before, turn, cut, pause, shortest, longest: what was chosen, or the usual.
    Q_PROPERTY(QVariantMap settings READ settings NOTIFY changed)
    // The first and the second person. Each has: placed, where (in words), tracked, count (stretches of speech).
    Q_PROPERTY(QVariantList people READ people NOTIFY changed)
    Q_PROPERTY(bool two READ two WRITE setTwo NOTIFY changed)      // there is a second person
    Q_PROPERTY(bool told READ told NOTIFY changed)                 // their voices have been told apart
    Q_PROPERTY(bool alike READ alike NOTIFY changed)               // but sound like only one
    Q_PROPERTY(bool complete READ complete NOTIFY changed)         // everyone has their place, so the keyframes can be made
    // The views for silences, in words.
    Q_PROPERTY(QStringList others READ others NOTIFY changed)
    Q_PROPERTY(bool forwards READ forwards NOTIFY changed)
    Q_PROPERTY(bool backwards READ backwards NOTIFY changed)
    Q_PROPERTY(QVariantList ownOthers READ ownOthers NOTIFY changed)  // those that are neither: name, index

public:
    VoiceSwitch(Player* player, Project* project, QObject* parent = nullptr);
    ~VoiceSwitch() override;

    bool ready() const { return m_player->is360() && !m_player->loading() && m_player->motion() != "reading"; }
    bool running() const { return m_running; }
    double progress() const { return m_progress; }
    QString message() const { return m_message; }
    bool failed() const { return m_failed; }
    bool heard() const;
    int count() const;
    double seconds() const;
    QVariantList stretches() const;
    QVariantMap settings() const { return settingsOf(m_project->here()); }
    QVariantList people() const;
    bool two() const { return m_project->setting("speech.two").toBool(); }
    void setTwo(bool on);  // needs to listen again, for the voices
    bool told() const { return m_project->here().settings.contains("speech.voices"); }
    bool alike() const;
    bool complete() const;
    QStringList others() const;
    bool forwards() const { return has(false); }
    bool backwards() const { return has(true); }
    QVariantList ownOthers() const;
    // Where speakers.onnx is. By default the "tracker" folder beside the program.
    void setModelFolder(const std::filesystem::path& folder) { m_folder = folder; }

    Q_INVOKABLE void listen();
    Q_INVOKABLE void tellVoices();  // once there are two people; setTwo does it too
    Q_INVOKABLE void stop();
    Q_INVOKABLE void set(const QString& name, const QVariant& value);
    // `person` is 1 or 2.
    Q_INVOKABLE void personHere(int person);     // the view on screen shows them, and they stay in that place
    Q_INVOKABLE void personTracked(int person);  // they are the subject the view follows
    void setPath(int person, std::shared_ptr<const SubjectPath> path);  // they were tracked; joins what is known from before
    Q_INVOKABLE void zoomHere(int person);       // show them as large as the view on screen
    Q_INVOKABLE void give(double time, int person);  // it is they who speak at this clip time
    Q_INVOKABLE void swapVoices();
    Q_INVOKABLE void show(bool backwards, bool on);  // one of the usual views for silences
    Q_INVOKABLE void addOther();        // the view on screen is one for silences
    Q_INVOKABLE void removeOther(int index);
    Q_INVOKABLE void toggle(double time);  // leaves out the stretch of speech at this clip time, or takes it back
    Q_INVOKABLE void make();            // the keyframes, in place of those within the trim

    // Everything chosen here, for whoever makes the keyframes.
    struct Plan {
        std::vector<Speech> speech;   // without what was left out
        TurnSettings how;
        std::vector<Aim> speakers;    // those who said where they are, the first person first
        std::vector<Aim> views;       // for silences, at least one
    };
    Plan plan() const;
    // For any section: whoever speaks most between these times.
    static std::optional<Aim> speakerOf(const Section& s, double from, double to);

signals:
    void changed();
    void progressChanged();

private:
    static QVariantMap settingsOf(const Section& s);
    static const Conversation& talkOf(const Section& s);
    static const std::vector<Speech>& speechOf(const Section& s) { return talkOf(s).speech; }
    static std::optional<Aim> personOf(const Section& s, int person);
    bool has(bool backwards) const;
    void place(int person, const QVariantMap& where);
    void start(std::function<void()> work);
    void onProgress(double done);  // from the thread
    static bool isOff(const Section& s, const Speech& w);
    QVariantMap viewNow() const;
    void say(const QString& message, bool failed);
    void onListened(const QString& clip, std::optional<Heard> heard, const std::string& error);

    Player* m_player;
    Project* m_project;
    std::thread m_thread;
    std::atomic<bool> m_cancel{false};
    std::filesystem::path m_folder;
    QHash<QString, QString> m_known;  // what was heard in each clip since the program started
    QHash<QString, QString> m_knownVoices;
    QString m_message;
    double m_progress = 0;
    bool m_running = false, m_failed = false, m_making = false;
};

}  // namespace e360
