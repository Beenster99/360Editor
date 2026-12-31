// Decodes for the player on its own thread: one stretch of a clip, and then the next one without a pause.
#pragma once

#include "app/SectionSound.h"
#include "clean/SoundCleaner.h"
#include "media/ClipReader.h"
#include "media/SoundPacer.h"

#include <atomic>
#include <QString>
#include <QThread>
#include <condition_variable>
#include <deque>
#include <functional>
#include <future>
#include <mutex>

namespace e360 {

// Part of a clip to play.
struct Stretch {
    int id = 0;
    std::filesystem::path clip;  // the original
    std::filesystem::path file;  // what is read: the original, or a smaller version of it
    bool light = false;          // `file` is a light copy, see ReaderOptions::lightOf
    bool lensSwapped = false;
    double from = 0;
    double to = -1;  // the first moment left out, or -1 for the end of the clip. A real time when `out` is used.
    Joint in, out;   // how it takes over from the stretch before, and the next one from it. In watched time, see Pace.
    Pace pace;
    SoundCleaning clean;
    // Not the reader's business: what the player does with it.
    double at = -1;      // where on the timeline it starts, or -1 when it isn't on one
    double volume = 1;
    bool samePart(const Stretch& o) const {
        return file == o.file && lensSwapped == o.lensSwapped && from == o.from && to == o.to && in == o.in && out == o.out && pace == o.pace && clean == o.clean;
    }
};

struct Course {
    Stretch now;
    std::optional<Stretch> before, next;
};

// Owns the readers. Keeps a short queue of decoded frames ahead of the player and answers only the newest seek, so
// dragging the timeline never builds up a backlog. The next stretch is opened shortly before it is needed. The clip
// before it stays open too, so that going back is quick.
class DecodeThread : public QThread {
public:
    // How many frames are decoded ahead, as long as they fit in the memory that setLimits allows.
    static constexpr size_t kAhead = 8;
    // Eight 10-bit 8K frame pairs take about 710 MB.
    static constexpr int kMegabytes = 750;
    // For the frames that wait, and how many clips stay open besides those being played. More memory lets more frames wait.
    void setLimits(int megabytes, int keepOpen);

    // Playing time runs on from one stretch into the next. It is watched time plus `shift`, which a seek puts back to 0.
    struct Frame {
        FrameSet set;
        double shift = 0;
        double watched = 0;  // see Pace
        int stretch = 0;
        std::shared_ptr<const ClipInfo> clip;
        // The picture of the stretch before or after, while one turns into the other.
        std::optional<FrameSet> beside;
        std::shared_ptr<const ClipInfo> besideClip;
        double due() const { return watched + shift; }
    };
    struct Sound {
        double due;
        std::vector<int16_t> samples;
        int line;     // see SoundQueue
        int stretch;  // whose sound it is
    };

    using Opened = std::function<void(int, std::shared_ptr<const ClipInfo>, QString)>;
    explicit DecodeThread(Opened opened);
    ~DecodeThread() override;

    // Answers through Opened. Nothing is decoded until the first seek.
    // `anew` first closes every file that is open.
    void open(int job, Stretch stretch, bool anew = false);
    void seek(Course course, double seconds, bool exact);
    // Changes what follows the stretch that is playing, while it plays. False if frames that are already waiting are
    // wrong now, and only a seek can help.
    bool change(const Course& course);

    // The newest frame due at `now`, dropping any older ones and counting them in `skipped`.
    std::optional<Frame> take(double now, int& skipped);
    std::vector<Sound> takeSound();
    // How many frames wait, and whether no more will come.
    std::pair<size_t, bool> state();
    bool plenty();  // enough wait to start playing
    size_t depth();  // how many may wait

protected:
    void run() override;

private:
    struct OpenRequest { int job; Stretch stretch; bool anew; };
    struct SeekRequest { Course course; double seconds; bool exact; };
    struct Source {
        std::filesystem::path file;
        bool lensSwapped = false;
        std::unique_ptr<ClipReader> reader;
        std::shared_ptr<const ClipInfo> info;
        bool fits(const Stretch& s) const { return reader && file == s.file && lensSwapped == s.lensSwapped; }
    };
    // A source being read for a stretch.
    struct Feed {
        int id = 0;  // of the stretch, 0 for none
        int line = 0;
        Source source;
        std::optional<FrameSet> held, ahead;
        std::vector<int16_t> early;  // sound taken before anyone asked
        double earlyTime = 0;
        double soundTo = 0;   // how far into the clip the sound has been read
        double skipTo = -1;   // frames before this have been shown already
        bool over = false;
        std::unique_ptr<SoundCleaner> cleaner;  // when its sound is cleaned up
        std::optional<SoundPacer> pacer;  // when it doesn't play at its own speed

        std::optional<FrameSet> next();
        // The frame shown at `t`, or the nearest there is. Only goes forward.
        const std::optional<FrameSet>& at(double t);
        std::vector<int16_t> takeSound(double& time);
    };

    static Source openSource(const Stretch& s, std::string& error);
    static Feed prepare(const Stretch& s, int line);
    static SectionSound soundOf(const Stretch& s);
    Source obtain(const Stretch& s, std::string& error);
    void rest(Feed& feed);
    void prepareSoon(const Stretch& next);
    // Makes m_side show this stretch from `t` on.
    void bringSide(const Stretch& s, double t, bool exact);
    void hear(Feed& feed, const Stretch& s, double shift, std::vector<Sound>& out, bool last = false);
    void discard();
    size_t room() const;  // the same as depth(), with the mutex held
    bool ended() const { return m_done && !(m_next && m_exact); }

    // Only for this thread's own use.
    Feed m_main, m_side;  // the stretch that is playing, and the one that shows beside it
    std::vector<Source> m_idle;  // open, but not in use
    std::future<Feed> m_coming;
    int m_comingId = 0, m_lines = 0;
    double m_lastDue = -1e9;  // of the newest frame that was handed over

    Opened m_opened;
    std::mutex m_mutex;  // guards everything below
    std::condition_variable m_wake;
    std::optional<OpenRequest> m_open;
    std::optional<SeekRequest> m_seek;
    Stretch m_now;
    std::optional<Stretch> m_before, m_next;
    double m_shift = 0;
    bool m_exact = false;
    bool m_done = true;  // everything of m_now has been decoded
    std::deque<Frame> m_frames;
    std::vector<Sound> m_sound;
    int m_generation = 0;
    int m_megabytes = kMegabytes;
    std::atomic<size_t> m_keepOpen = 1;  // read with and without the mutex
    bool m_quit = false;
};

}  // namespace e360
