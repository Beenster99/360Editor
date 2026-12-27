// Decodes for the player on its own thread: one stretch of a clip, and then the next one without a pause.
#pragma once

#include "media/ClipReader.h"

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
    std::filesystem::path file;  // what is read: the original, or the small preview file beside it
    bool lensSwapped = false;
    double from = 0;
    double to = -1;  // the first moment left out, or -1 for the end of the clip
    bool samePart(const Stretch& o) const { return file == o.file && lensSwapped == o.lensSwapped && from == o.from && to == o.to; }
};

// Owns the readers. Keeps a short queue of decoded frames ahead of the player and answers only the newest seek, so
// dragging the timeline never builds up a backlog. The next stretch is opened shortly before it is needed. The clip
// before it stays open too, so that going back is quick.
class DecodeThread : public QThread {
public:
    // Eight 8K frame pairs take about 350 MB.
    static constexpr size_t kAhead = 8;

    // Playing time runs on from one stretch into the next. It is clip time plus `shift`, which a seek puts back to 0.
    struct Frame {
        FrameSet set;
        double shift = 0;
        int stretch = 0;
        std::shared_ptr<const ClipInfo> clip;
        double due() const { return set.time + shift; }
    };
    struct Sound {
        double due;
        std::vector<int16_t> samples;
    };

    using Opened = std::function<void(int, std::shared_ptr<const ClipInfo>, QString)>;
    explicit DecodeThread(Opened opened);
    ~DecodeThread() override;

    // Answers through Opened. Nothing is decoded until the first seek.
    void open(int job, Stretch stretch);
    void seek(Stretch stretch, std::optional<Stretch> next, double seconds, bool exact);
    // Changes where the stretch that is playing ends and what follows, while it plays. False if frames that are
    // already waiting are wrong now, and only a seek can help.
    bool change(const Stretch& stretch, const std::optional<Stretch>& next);

    // The newest frame due at `now`, dropping any older ones and counting them in `skipped`.
    std::optional<Frame> take(double now, int& skipped);
    std::vector<Sound> takeSound();
    // How many frames wait, and whether no more will come.
    std::pair<size_t, bool> state();

protected:
    void run() override;

private:
    struct OpenRequest { int job; Stretch stretch; };
    struct SeekRequest { Stretch stretch; std::optional<Stretch> next; double seconds; bool exact; };
    struct Source {
        std::filesystem::path file;
        bool lensSwapped = false;
        std::unique_ptr<ClipReader> reader;
        std::shared_ptr<const ClipInfo> info;
        bool fits(const Stretch& s) const { return reader && file == s.file && lensSwapped == s.lensSwapped; }
    };
    // A stretch opened early, with its first frame decoded.
    struct Prepared {
        Source source;
        std::optional<FrameSet> frame;
        std::vector<int16_t> samples;
        double soundTime = 0;
    };

    static Source openSource(const Stretch& s, std::string& error);
    static Prepared prepare(const Stretch& s);
    static void cutSound(std::vector<int16_t>& samples, double time, double end);
    bool use(const Stretch& s, std::string& error);
    void prepareSoon(const Stretch& next);
    void discard();
    bool ended() const { return m_done && !(m_next && m_exact); }

    // Only for this thread's own use.
    Source m_source, m_spare;
    std::future<Prepared> m_coming;
    int m_comingId = 0;
    double m_soundTo = 0;  // how far into the clip the sound has been read

    Opened m_opened;
    std::mutex m_mutex;  // guards everything below
    std::condition_variable m_wake;
    std::optional<OpenRequest> m_open;
    std::optional<SeekRequest> m_seek;
    Stretch m_now;
    std::optional<Stretch> m_next;
    double m_shift = 0;
    bool m_exact = false;
    bool m_done = true;  // everything of m_now has been decoded
    std::deque<Frame> m_frames;
    std::vector<Sound> m_sound;
    int m_generation = 0;
    bool m_quit = false;
};

}  // namespace e360
