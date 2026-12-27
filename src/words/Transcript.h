// What is said on the timeline, as the person sees it: a text to read, to correct and to cut the video by, and captions.
// Reading runs on its own thread. The words of a clip are kept in the setting `words.said` of all its sections, in clip
// time; everything else here is worked out from the sections as they are now, so it follows every edit.
#pragma once

#include "project/Project.h"
#include "words/ReaderFiles.h"
#include "words/Words.h"

#include <QHash>
#include <QObject>
#include <QVariantMap>
#include <atomic>
#include <thread>

namespace e360 {

class Transcript : public QObject {
    Q_OBJECT
    Q_PROPERTY(e360::ReaderFiles* files READ files CONSTANT)
    Q_PROPERTY(bool running READ running NOTIFY changed)
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(int unread READ unread NOTIFY changed)  // clips here that nobody has listened to yet
    Q_PROPERTY(int clips READ clips NOTIFY changed)    // clips here
    // Of the timeline, or of the clip that is looked at on its own.
    Q_PROPERTY(QString text READ text NOTIFY textChanged)
    Q_PROPERTY(int count READ count NOTIFY textChanged)
    Q_PROPERTY(int current READ current NOTIFY currentChanged)  // the word at the playhead, or -1
    Q_PROPERTY(int captionCount READ captionCount NOTIFY changed)

public:
    Transcript(Player* player, Project* project, QObject* parent = nullptr);
    ~Transcript() override;

    ReaderFiles* files() { return &m_files; }
    bool running() const { return m_running; }
    double progress() const { return m_progress; }
    QString message() const { return m_message; }
    int unread() const { return int(clipsHere(true).size()); }
    int clips() const { return int(clipsHere(false).size()); }
    QString text() const { return m_text; }
    int count() const { return int(m_said.size()); }
    int current() const { return m_current; }
    int captionCount() const { return int(captions().size()); }

    Q_INVOKABLE void listen();  // to every clip here that is still unread
    Q_INVOKABLE void listenAgain();  // to all of them, which forgets corrections
    Q_INVOKABLE void stop();
    // The words that places `from` to `to` in the text touch: first, last, count, text, from and to (places), start and end
    // (seconds here), together (they belong to one clip, so that they can be corrected). Empty when there are none.
    Q_INVOKABLE QVariantMap words(int from, int to) const;
    Q_INVOKABLE QVariantMap word(int index) const { return about(index, index); }
    Q_INVOKABLE void goTo(int word);
    Q_INVOKABLE void cut(int first, int last);   // takes them out of the video
    Q_INVOKABLE void mark(int first, int last);  // makes them the part of the clip to add to the timeline
    Q_INVOKABLE void correct(int first, int last, const QString& text);
    Q_INVOKABLE bool saveSubtitles(const QUrl& file);
    Q_INVOKABLE QUrl suggestedFile() const;

    QByteArray subtitles() const;  // the captions as an .srt file

    // As titles, for whoever draws them in a picture of this shape. Empty when captions are off.
    std::vector<Title> captionTitles(double aspect) const;

signals:
    void changed();
    void textChanged();
    void currentChanged();
    void progressChanged();

private:
    // A word in its place.
    struct Said {
        int section = -1;        // on the timeline, or -1 for a clip on its own
        size_t index = 0;        // among the words of its clip
        double start = 0, end = 0;  // seconds here
        int from = 0, to = 0;    // places in the text
    };
    using Words = std::shared_ptr<const std::vector<Word>>;
    Words wordsOf(const Section& s) const;
    const Section& sectionOf(const Said& w) const;
    std::vector<Said> collect(int section) const;
    QStringList clipsHere(bool unread) const;
    QVariantMap about(int first, int last) const;
    const std::vector<Caption>& captions() const;
    std::vector<Caption> captionsFor(double aspect) const;
    void refresh();
    void follow();
    void start(const QStringList& clips);
    void onRead(const QString& clip, const std::optional<std::vector<Word>>& words, const QString& error);
    void keep(const QString& clip, const std::vector<Word>& words);
    void onDone();

    Player* m_player;
    Project* m_project;
    ReaderFiles m_files;
    std::thread m_thread;
    std::atomic<bool> m_cancel{false};
    mutable std::vector<std::pair<QString, Words>> m_unpacked;
    mutable struct {
        int version = -1;
        std::vector<Word> words;  // on the timeline's clock
        std::vector<Caption> captions;
    } m_made;
    std::vector<Said> m_said;
    QString m_text, m_message;
    double m_progress = 0;
    int m_current = -1;
    bool m_running = false;
};

}  // namespace e360
