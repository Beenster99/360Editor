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

// Puts decoded sound on the export's own time line, which starts at 0.
class SoundLine {
public:
    SoundLine(EncodeBehind& encoder, double start, int64_t length) : m_encoder(encoder), m_start(start), m_length(length) {}
    int64_t missing() const { return m_length - m_written; }

    bool add(const DecodeAhead::Item& item) {
        if (item.sound.empty()) return true;
        constexpr int64_t kSlack = ClipReader::kAudioRate / 50;  // rounding in the file's time stamps, not a gap
        const auto at = int64_t(std::llround((item.soundTime - m_start) * ClipReader::kAudioRate));
        int64_t skip = 0;
        if (const int64_t gap = at - m_written; m_written == 0 || std::abs(gap) > kSlack) {
            if (gap > 0) {
                if (!write(std::vector<int16_t>(size_t(std::min(gap, missing())) * 2))) return false;
            } else {
                skip = -gap;
            }
        }
        const int64_t n = std::min(int64_t(item.sound.size() / 2) - skip, missing());
        const int16_t* from = item.sound.data() + skip * 2;
        return n <= 0 || write({from, from + n * 2});
    }

private:
    bool write(std::vector<int16_t> samples) {
        if (samples.empty()) return true;
        m_written += int64_t(samples.size() / 2);
        return m_encoder.sound(std::move(samples));
    }
    EncodeBehind& m_encoder;
    double m_start;
    int64_t m_length, m_written = 0;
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

void exportTo(const std::filesystem::path& file, const ExportSettings& s, QOffscreenSurface* surface,
              const std::atomic<bool>& cancel, const ExportProgress& progress, ExportResult& result) {
    ReaderOptions how = s.reader;
    how.keepOnCard = true;
    auto reader = ClipReader::open(s.clip, how, result.error);
    if (!reader) return;
    const ClipInfo& info = reader->info();
    double start = std::clamp(s.start, 0.0, info.duration);
    const double end = s.end > 0 ? std::min(s.end, info.duration) : info.duration;
    const Rate rate = exactRate(s.fps > 0 ? s.fps : info.fps);
    const double fps = rate.value();
    // The small allowance stops a rounding error adding a frame.
    auto total = int64_t(std::ceil((end - start) * fps - 0.01));
    if (total <= 0) {
        result.error = "There is nothing between the start and the end of the export.";
        return;
    }
    if (start > 0 && !reader->seek(start, true)) {
        result.error = "The start of the export could not be found in the clip.";
        return;
    }
    auto renderer = FrameRenderer::create(s.width, s.height, layoutFor(s.codec), surface, result.error);
    if (!renderer) return;
    renderer->setLook(s.look);

    WriterOptions options;
    options.codec = s.codec;
    options.width = s.width;
    options.height = s.height;
    options.fps = rate;
    options.bitRate = s.bitRate;
    options.sound = s.sound && info.hasAudio;
    options.encoder = s.encoder;
    auto writer = VideoWriter::open(file, options, result.error);
    if (!writer) return;
    result.encoder = writer->encoderName();

    DecodeAhead decoder(*reader);
    const auto first = decoder.take();
    if (!first.frame) {
        result.error = "No pictures could be read from the clip.";
        return;
    }
    // Some clips have sound a moment before the first picture. Begin with the picture, not with copies of it.
    if (first.frame->time > start) {
        start = first.frame->time;
        total = std::max<int64_t>(1, int64_t(std::ceil((end - start) * fps - 0.01)));
    }
    progress(0, total, result.encoder);
    EncodeBehind encoder(*writer);
    const auto encoderFailed = [&] { encoder.finish(result.error); };
    SoundLine sound(encoder, start, options.sound ? int64_t(double(total) / fps * ClipReader::kAudioRate) : 0);
    if (!sound.add(first)) return encoderFailed();
    std::optional<FrameSet> now, next = first.frame;
    bool ended = false;
    const auto advance = [&] {
        auto item = decoder.take();
        ended = !item.frame;
        now = std::move(next);
        next = std::move(item.frame);
        return sound.add(item);
    };
    QByteArray picture;
    for (int64_t n = 0; n < total; ++n) {
        const double t = start + double(n) / fps;
        // Show the frame nearest to t. Just under half a frame, so doubling the rate repeats every frame evenly.
        while (!now || (next && next->time <= t + 0.4 / info.fps)) {
            if (cancel) break;
            if (!advance()) return encoderFailed();
        }
        if (cancel) {
            result.cancelled = true;
            return;
        }
        // The last picture has had its time. A clip's stated length also covers its sound, which often runs on.
        if (ended && t > now->time + 0.75 / info.fps) break;
        const CameraPose pose = s.camera ? s.camera(t) : CameraPose{};
        // The camera moves on the export's clock, but shake belongs to the moment the frame was taken.
        const Rotation steady = s.stabilizer ? s.stabilizer->bodyFromView(now->time, s.stabilize) : kNoRotation;
        if (!renderer->draw(info, *now, pose, steady, s.join, picture, result.error)) return;
        if (!encoder.picture(std::move(picture))) return encoderFailed();
        progress(++result.frames, total, result.encoder);
    }
    if (const double short_ = double(total - result.frames) / fps; short_ > 0.5)
        result.warning = "The clip could only be read up to " + clockText(start + double(result.frames) / fps) +
                         ", so the export is " + clockText(short_) + " shorter than expected.";
    // Sound is stored a little behind the pictures. Give up a second past the end, when there is simply none.
    while (sound.missing() > 0 && !ended && !cancel && next->time < end + 1.0)
        if (!advance()) return encoderFailed();
    if (cancel) {
        result.cancelled = true;
        return;
    }
    result.directPictures = renderer->directPictures();
    result.ok = encoder.finish(result.error);
}

}  // namespace

ExportResult runExport(const ExportSettings& settings, QOffscreenSurface* surface, const std::atomic<bool>& cancel,
                       const ExportProgress& progress) {
    const StayAwake awake;
    ExportResult result;
    std::error_code ec;
    // Originals are read only, whatever name was typed.
    if (std::filesystem::equivalent(settings.clip, settings.output, ec)) {
        result.error = "That is the original clip. Choose another name for the export.";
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
