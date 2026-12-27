#include "export/ExportJob.h"

#include "export/FrameRenderer.h"

#include <QByteArray>
#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <mutex>
#include <thread>

#ifdef _WIN32
#include <windows.h>
#endif

namespace e360 {
namespace {

// Decodes on its own thread, a few frames ahead of the drawing.
class DecodeAhead {
public:
    struct Item {
        std::optional<FrameSet> frame;  // empty at the end of the clip
        std::vector<int16_t> sound;
        double soundTime = 0;
    };
    explicit DecodeAhead(ClipReader& reader) : m_thread([this, &reader] { run(reader); }) {}
    ~DecodeAhead() {
        {
            std::lock_guard lock(m_mutex);
            m_quit = true;
        }
        m_wake.notify_all();
        m_thread.join();
    }
    // Must not be called again once an item without a frame has come out.
    Item take() {
        std::unique_lock lock(m_mutex);
        m_wake.wait(lock, [&] { return !m_items.empty(); });
        Item item = std::move(m_items.front());
        m_items.pop_front();
        m_wake.notify_all();
        return item;
    }

private:
    static constexpr size_t kAhead = 4;

    void run(ClipReader& reader) {
        for (bool more = true; more;) {
            Item item;
            item.frame = reader.next();
            item.sound = reader.takeAudio(item.soundTime);
            more = item.frame.has_value();
            std::unique_lock lock(m_mutex);
            m_wake.wait(lock, [&] { return m_quit || m_items.size() < kAhead; });
            if (m_quit) return;
            m_items.push_back(std::move(item));
            m_wake.notify_all();
        }
    }

    std::mutex m_mutex;
    std::condition_variable m_wake;
    std::deque<Item> m_items;
    bool m_quit = false;
    std::thread m_thread;  // last, so the rest exists before it starts
};

// Encodes on its own thread, so that drawing the next frame doesn't wait for it.
class EncodeBehind {
public:
    explicit EncodeBehind(VideoWriter& writer) : m_writer(writer), m_thread([this] { run(); }) {}
    ~EncodeBehind() { stop(true); }

    // Both return false once the encoder has failed; the reason comes from finish().
    bool picture(QByteArray pixels) { return push({std::move(pixels), {}}); }
    bool sound(std::vector<int16_t> samples) { return push({{}, std::move(samples)}); }

    // Waits for everything to be encoded. False with `error` set if something could not be.
    bool finish(std::string& error) {
        stop(false);
        if (!m_failed) return m_writer.finish(error);
        error = m_error;
        return false;
    }

private:
    struct Item {
        QByteArray picture;
        std::vector<int16_t> sound;
    };
    static constexpr size_t kWaiting = 3;  // pictures

    bool push(Item item) {
        std::unique_lock lock(m_mutex);
        const bool picture = !item.picture.isEmpty();
        m_wake.wait(lock, [&] { return m_failed || !picture || m_pictures < kWaiting; });
        if (m_failed) return false;
        m_pictures += picture;
        m_items.push_back(std::move(item));
        m_wake.notify_all();
        return true;
    }

    void stop(bool discard) {
        {
            std::lock_guard lock(m_mutex);
            m_ending = true;
            if (discard) m_items.clear();
        }
        m_wake.notify_all();
        if (m_thread.joinable()) m_thread.join();
    }

    void run() {
        std::unique_lock lock(m_mutex);
        for (;;) {
            m_wake.wait(lock, [&] { return m_ending || !m_items.empty(); });
            if (m_items.empty()) return;
            const Item item = std::move(m_items.front());
            m_items.pop_front();
            lock.unlock();
            std::string error;
            const bool picture = !item.picture.isEmpty();
            const bool ok = picture ? m_writer.writePicture(reinterpret_cast<const uint8_t*>(item.picture.constData()), error)
                                    : m_writer.writeSound(item.sound.data(), item.sound.size() / 2, error);
            lock.lock();
            m_pictures -= picture;
            if (!ok) {
                m_failed = true;
                m_error = error;
            }
            m_wake.notify_all();
            if (!ok) return;
        }
    }

    VideoWriter& m_writer;
    std::mutex m_mutex;
    std::condition_variable m_wake;
    std::deque<Item> m_items;
    size_t m_pictures = 0;
    bool m_ending = false, m_failed = false;
    std::string m_error;
    std::thread m_thread;  // last, so the rest exists before it starts
};

// Puts decoded sound on the export's own time line, which starts at 0. Counts in samples.
class SoundLine {
public:
    explicit SoundLine(EncodeBehind& encoder) : m_encoder(encoder) {}
    // The next part runs from `from` to `to` on the line, and starts at `start` seconds of its clip.
    void begin(double start, int64_t from, int64_t to) {
        m_start = start;
        m_from = from;
        m_to = to;
        m_fresh = true;
    }
    // The part turned out shorter than planned.
    void endAt(int64_t to) { m_to = to; }
    int64_t missing() const { return std::max<int64_t>(0, m_to - m_written); }

    bool add(const DecodeAhead::Item& item) {
        if (item.sound.empty()) return true;
        constexpr int64_t kSlack = ClipReader::kAudioRate / 50;  // rounding in the file's time stamps, not a gap
        const auto at = m_from + int64_t(std::llround((item.soundTime - m_start) * ClipReader::kAudioRate));
        int64_t skip = 0;
        if (const int64_t gap = at - m_written; std::exchange(m_fresh, false) || std::abs(gap) > kSlack) {
            if (gap > 0) {
                if (!silence(gap)) return false;
            } else {
                skip = -gap;
            }
        }
        const int64_t n = std::min(int64_t(item.sound.size() / 2) - skip, missing());
        const int16_t* from = item.sound.data() + skip * 2;
        return n <= 0 || write({from, from + n * 2});
    }
    bool silence(int64_t samples) { return write(std::vector<int16_t>(size_t(std::min(samples, missing())) * 2)); }

private:
    bool write(std::vector<int16_t> samples) {
        if (samples.empty()) return true;
        m_written += int64_t(samples.size() / 2);
        return m_encoder.sound(std::move(samples));
    }
    EncodeBehind& m_encoder;
    double m_start = 0;
    int64_t m_from = 0, m_to = 0, m_written = 0;
    bool m_fresh = true;
};

// Keeps Windows from going to sleep half way through.
struct StayAwake {
#ifdef _WIN32
    StayAwake() { SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED); }
    ~StayAwake() { SetThreadExecutionState(ES_CONTINUOUS); }
#endif
};

std::string clockText(double s) {
    char text[32];
    std::snprintf(text, sizeof text, "%d:%05.2f", int(s) / 60, s - int(s) / 60 * 60);
    return text;
}

std::string nameOf(const std::filesystem::path& p) {
    const auto name = p.filename().u8string();
    return {name.begin(), name.end()};
}

void exportTo(const std::filesystem::path& file, const ExportSettings& s, QOffscreenSurface* surface,
              const std::atomic<bool>& cancel, const ExportProgress& progress, ExportResult& result) {
    const bool several = s.parts.size() > 1;
    const auto fail = [&](const ExportPart& p, std::string why) {
        result.error = several ? "\"" + nameOf(p.clip) + "\": " + why : std::move(why);
    };
    std::unique_ptr<FrameRenderer> renderer;
    std::unique_ptr<VideoWriter> writer;
    std::unique_ptr<EncodeBehind> encoder;
    std::optional<SoundLine> sound;
    const auto encoderFailed = [&] { encoder->finish(result.error); };
    Rate rate;
    double fps = 0;
    int64_t all = 0;           // frames in the whole export, as far as is known
    double planned = 0;        // where the current part starts, in seconds of the export
    double unread = 0;         // seconds that clips turned out not to have
    std::string shortClip;     // where the most recent of those were missing
    double later = 0;          // the length of the parts after this one
    for (const ExportPart& p : s.parts) later += p.end > 0 ? std::max(0.0, p.end - p.start) : 0;

    for (const ExportPart& part : s.parts) {
        later -= part.end > 0 ? std::max(0.0, part.end - part.start) : 0;
        ReaderOptions how = part.reader;
        how.keepOnCard = true;
        std::string why;
        auto reader = ClipReader::open(part.clip, how, why);
        if (!reader) return fail(part, why);
        const ClipInfo& info = reader->info();
        double start = std::clamp(part.start, 0.0, info.duration);
        const double end = part.end > 0 ? std::min(part.end, info.duration) : info.duration;
        if (!writer) {
            rate = exactRate(s.fps > 0 ? s.fps : info.fps);
            fps = rate.value();
        }
        // Each part ends on the frame nearest to where it should, so that many short parts don't add up to a drift.
        // The small allowance stops a rounding error adding a frame.
        const int64_t before = result.frames;
        const auto framesUntil = [&](double t) { return int64_t(std::ceil(t * fps - 0.01)); };
        int64_t total = framesUntil(planned + end - start) - before;
        if (total <= 0) {
            if (several) {
                planned += std::max(0.0, end - start);
                continue;
            }
            return fail(part, "There is nothing between the start and the end of the export.");
        }
        if (start > 0 && !reader->seek(start, true)) return fail(part, "The start of the export could not be found in the clip.");
        if (!renderer) {
            renderer = FrameRenderer::create(s.width, s.height, layoutFor(s.codec), surface, result.error);
            if (!renderer) return;
            WriterOptions options;
            options.codec = s.codec;
            options.width = s.width;
            options.height = s.height;
            options.fps = rate;
            options.bitRate = s.bitRate;
            options.sound = s.sound && (several || info.hasAudio);
            options.encoder = s.encoder;
            writer = VideoWriter::open(file, options, result.error);
            if (!writer) return;
            result.encoder = writer->encoderName();
            encoder = std::make_unique<EncodeBehind>(*writer);
            sound.emplace(*encoder);
        }
        renderer->changeClip();
        renderer->setLook(part.look);

        DecodeAhead decoder(*reader);
        const auto first = decoder.take();
        if (!first.frame) return fail(part, "No pictures could be read from the clip.");
        // Some clips have sound a moment before the first picture. Begin with the picture, not with copies of it.
        if (first.frame->time > start) {
            start = first.frame->time;
            total = std::max<int64_t>(1, framesUntil(planned + end - start) - before);
        }
        all = std::max(before + total, framesUntil(planned + end - start + later));
        progress(result.frames, all, result.encoder);
        const auto samplesAt = [&](int64_t frame) { return int64_t(double(frame) / fps * ClipReader::kAudioRate); };
        const bool wantSound = s.sound && (several || info.hasAudio);
        // Where in the clip the part's first frame falls: up to a frame after `start`, because frames are shared by all parts.
        const double offset = double(before) / fps - planned;
        sound->begin(start + offset, wantSound ? samplesAt(before) : 0, wantSound ? samplesAt(before + total) : 0);
        if (!sound->add(first)) return encoderFailed();
        std::optional<FrameSet> now, next = first.frame;
        bool ended = false;
        const auto advance = [&] {
            auto item = decoder.take();
            ended = !item.frame;
            now = std::move(next);
            next = std::move(item.frame);
            return sound->add(item);
        };
        QByteArray picture;
        int64_t n = 0;
        for (; n < total; ++n) {
            const double t = start + offset + double(n) / fps;
            // Show the frame nearest to t. Just under half a frame, so doubling the rate repeats every frame evenly.
            // Never one from beyond the end: between two parts it would flash by.
            while (!now || (next && next->time <= t + 0.4 / info.fps && next->time < end - 0.25 / info.fps)) {
                if (cancel) break;
                if (!advance()) return encoderFailed();
            }
            if (cancel) {
                result.cancelled = true;
                return;
            }
            // The last picture has had its time. A clip's stated length also covers its sound, which often runs on.
            if (ended && t > now->time + 0.75 / info.fps) break;
            const CameraPose pose = part.camera ? part.camera(t) : CameraPose{};
            // The camera moves on the export's clock, but shake belongs to the moment the frame was taken.
            const Rotation steady = part.stabilizer ? part.stabilizer->bodyFromView(now->time, part.stabilize) : kNoRotation;
            if (!renderer->draw(info, *now, pose, steady, part.join, picture, result.error)) return;
            if (!encoder->picture(std::move(picture))) return encoderFailed();
            progress(++result.frames, std::max(all, result.frames), result.encoder);
        }
        planned += end - start;
        if (n < total) {
            const double missing = double(total - n) / fps;
            unread += missing;
            if (missing > 0.5) shortClip = (several ? "\"" + nameOf(part.clip) + "\"" : "The clip") + " could only be read up to " + clockText(start + double(n) / fps);
            planned = double(result.frames) / fps;
            if (several && wantSound) sound->endAt(samplesAt(result.frames));
        }
        // Sound is stored a little behind the pictures. Give up a second past the end, when there is simply none.
        while (sound->missing() > 0 && !ended && !cancel && next->time < end + 1.0)
            if (!advance()) return encoderFailed();
        if (cancel) {
            result.cancelled = true;
            return;
        }
        // The next part's sound must start in the right place, also when this one has none.
        if (several && !sound->silence(sound->missing())) return encoderFailed();
    }
    if (!encoder) {
        result.error = "There is nothing on the timeline to export.";
        return;
    }
    if (!shortClip.empty()) result.warning = shortClip + ", so the export is " + clockText(unread) + " shorter than expected.";
    result.directPictures = renderer->directPictures();
    result.ok = encoder->finish(result.error);
    if (result.ok) progress(result.frames, result.frames, result.encoder);
}

}  // namespace

ExportResult runExport(const ExportSettings& settings, QOffscreenSurface* surface, const std::atomic<bool>& cancel,
                       const ExportProgress& progress) {
    const StayAwake awake;
    ExportResult result;
    std::error_code ec;
    // Originals are read only, whatever name was typed.
    if (std::any_of(settings.parts.begin(), settings.parts.end(), [&](const ExportPart& p) { return std::filesystem::equivalent(p.clip, settings.output, ec); })) {
        result.error = "That is an original clip. Choose another name for the export.";
        return result;
    }
    // A second copy of the program may be exporting to the same name.
    auto part = settings.output;
    part += ".part";
    for (int i = 2; std::filesystem::exists(part, ec); ++i) {
        part = settings.output;
        part += "." + std::to_string(i) + ".part";
    }
    exportTo(part, settings, surface, cancel, progress, result);
    if (result.ok) {
        result.output = settings.output;
        std::filesystem::rename(part, result.output, ec);
        // The old file may be open in another program. Never throw away a finished export for that.
        for (int i = 2; ec && i < 100; ++i) {
            result.output = settings.output.parent_path() / settings.output.stem();
            result.output += " " + std::to_string(i) + settings.output.extension().string();
            std::error_code none;
            if (!std::filesystem::exists(result.output, none)) std::filesystem::rename(part, result.output, ec);
        }
        if (ec) {
            result.error = "The export finished but could not be renamed. Take .part off the end of its name.";
            result.ok = false;
            return result;
        }
    }
    if (!result.ok) std::filesystem::remove(part, ec);
    return result;
}

}  // namespace e360
