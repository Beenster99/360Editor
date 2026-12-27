#include "export/ExportJob.h"

#include "app/SectionSound.h"
#include "media/SoundPacer.h"
#include "export/FrameRenderer.h"
#include "render/Layer.h"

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

// Puts sound on the export's own time line, which starts at 0 and is counted in samples. Several parts may add to the
// same moment. What no part can add to any more goes to the encoder.
class SoundMixer {
public:
    SoundMixer(EncodeBehind& encoder, SoundBed music) : m_encoder(encoder), m_music(std::move(music)) {}

    // One part's place on it.
    struct Line {
        double start = 0;             // this moment of the part, in watched time (see Pace)...
        int64_t at = 0;               // ...plays here
        int64_t to = 0;               // and here it has to be silent again
        int64_t reached = 0;
        SectionSound sound;
        std::unique_ptr<SoundCleaner> cleaner;  // when its sound is cleaned up
        std::optional<SoundPacer> pacer;  // when it doesn't play at its own speed
        bool fresh = true;
        int64_t missing() const { return std::max<int64_t>(0, to - reached); }
    };

    void add(Line& line, const DecodeAhead::Item& item) {
        if ((item.sound.empty() && !line.pacer && !line.cleaner) || line.to <= 0) return;
        constexpr int64_t kSlack = ClipReader::kAudioRate / 50;  // rounding in the file's time stamps, not a gap
        std::vector<int16_t> samples = item.sound;
        double time = item.soundTime;
        if (line.cleaner) {
            line.cleaner->push(samples, time);
            if (!item.frame) line.cleaner->finish();
            samples = line.cleaner->take(time, item.frame ? 0.3 : 0);
        }
        if (line.pacer) samples = line.pacer->pace(std::move(samples), time, !item.frame);
        if (samples.empty()) return;
        line.sound.shape(samples, time);
        auto at = line.at + int64_t(std::llround((time - line.start) * ClipReader::kAudioRate));
        if (!std::exchange(line.fresh, false) && std::abs(at - line.reached) <= kSlack) at = line.reached;
        const int64_t first = std::max({at, line.reached, m_done}), last = std::min(at + int64_t(samples.size() / 2), line.to);
        if (first >= last) return;
        if (const auto need = size_t((last - m_done) * 2); m_sum.size() < need) m_sum.resize(need);
        for (int64_t i = first; i < last; ++i)
            for (int64_t c = 0; c < 2; ++c) m_sum[size_t((i - m_done) * 2 + c)] += samples[size_t((i - at) * 2 + c)];
        line.reached = last;
    }

    // Nothing will be added before this any more.
    bool flush(int64_t until) {
        if (until <= m_done) return true;
        std::vector<int16_t> out(size_t(until - m_done) * 2);
        if (m_sum.size() < out.size()) m_sum.resize(out.size());
        if (m_music) m_music(m_done, m_sum.data(), until - m_done);
        const size_t have = out.size();
        for (size_t i = 0; i < have; ++i) out[i] = int16_t(std::clamp(m_sum[i], -32768, 32767));
        m_sum.erase(m_sum.begin(), m_sum.begin() + ptrdiff_t(have));
        m_done = until;
        return m_encoder.sound(std::move(out));
    }

private:
    EncodeBehind& m_encoder;
    SoundBed m_music;
    std::vector<int32_t> m_sum;  // from m_done on
    int64_t m_done = 0;
};

// One part being read: its pictures by time, its sound straight into the mix.
struct PartReader {
    // Reads from `at` seconds of the clip.
    static std::unique_ptr<PartReader> open(const ExportPart& part, double at, std::string& why) {
        ReaderOptions how = part.reader;
        how.keepOnCard = true;
        auto reader = ClipReader::open(part.clip, how, why);
        if (!reader) return nullptr;
        if (at > 0 && !reader->seek(std::min(at, reader->info().duration), true)) {
            why = "The start of the export could not be found in the clip.";
            return nullptr;
        }
        std::unique_ptr<PartReader> p(new PartReader(part, std::move(reader)));
        p->first = p->decoder.take();
        if (!p->first.frame) {
            why = "No pictures could be read from the clip.";
            return nullptr;
        }
        p->next = p->first.frame;
        return p;
    }

    const ExportPart& part;
    std::unique_ptr<ClipReader> reader;
    std::shared_ptr<const ClipInfo> info;
    double start, end;  // seconds of the clip
    Pace pace;
    double watchedEnd;  // its start is `start` in both
    SoundMixer::Line line;
    DecodeAhead::Item first;  // its sound waits for begin()
    std::optional<FrameSet> now, next;
    bool ended = false;

    void begin(SoundMixer& mixer, double watched, int64_t at, int64_t to) {
        line.start = watched;
        line.at = at;
        line.to = to;
        if (part.clean.any()) line.cleaner = std::make_unique<SoundCleaner>(part.clean);
        if (!pace.plain()) line.pacer.emplace(pace);
        line.sound = {start, watchedEnd, part.in, part.out, part.volume};
        mixer.add(line, first);
        first = {};
    }
    void advance(SoundMixer& mixer) {
        auto item = decoder.take();
        ended = !item.frame;
        now = std::move(next);
        next = std::move(item.frame);
        mixer.add(line, item);
    }
    // Moves on to the frame nearest to t, but never to one at `limit` or later. Just under half a frame, so doubling the rate
    // repeats every frame evenly. Where frames are made in between, it is the last one before t instead.
    void show(double t, double frame, double limit, SoundMixer& mixer, const std::atomic<bool>& cancel) {
        const double early = (lacksFrames(t, frame) ? 0.02 : 0.4) / info->fps;
        while (!cancel && (!now || (next && next->time <= t + early && next->time < limit - 0.25 / info->fps))) advance(mixer);
    }
    // Whether the export needs more pictures here than the clip has, and is to make them.
    bool lacksFrames(double t, double frame) const {
        if (!part.extraFrames) return false;
        return pace.speedAt(t) * frame < 0.9 / info->fps;
    }
    std::optional<InBetween> between(double t, double frame) const {
        if (!next || !lacksFrames(t, frame)) return {};
        const double gap = next->time - now->time, on = gap > 0 ? (t - now->time) / gap : 0;
        // A real frame is better, and a hole in the clip is not to be filled with guesses.
        if (on < 0.02 || on >= 1 || gap > 0.25) return {};
        return InBetween{*next, body(next->time), on, part.extraFrames, shadow(next->time)};
    }
    Rotation body(double time) const { return part.stabilizer ? part.stabilizer->bodyFromView(time, part.stabilize) : kNoRotation; }
    ShadowSettings shadow(double time) const { return shadowAt(part.shadows, part.shadowStrength, part.stabilizer.get(), time); }
    // `frame` is how long one frame of the export lasts.
    Layer layer(double t, double frame) const {
        std::optional<Sweep> sweep;
        if (part.sweep && part.shutter > 0) {
            const double w = pace.watched(t), half = part.shutter * frame / 2;
            sweep = part.sweep(t, pace.clip(w - half), pace.clip(w + half));
        }
        // The camera moves on the export's clock, but shake belongs to the moment the frame was taken.
        return {info, *now, part.camera ? part.camera(t) : CameraPose{},
                body(now->time), part.join, part.look, part.effects, part.framing, shadow(now->time), sweep, between(t, frame)};
    }

private:
    PartReader(const ExportPart& p, std::unique_ptr<ClipReader> r)
        : part(p), reader(std::move(r)), info(std::make_shared<ClipInfo>(reader->info())), start(std::clamp(p.start, 0.0, info->duration)),
          end(p.end > 0 ? std::min(p.end, info->duration) : info->duration), pace(start, end, p.speed), watchedEnd(pace.watched(end)), decoder(*reader) {}
    DecodeAhead decoder;  // last, so that it stops before the reader goes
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
    const bool lasting = several || s.music;  // sound goes on where a clip has none
    const auto fail = [&](const ExportPart& p, std::string why) {
        result.error = several ? "\"" + nameOf(p.clip) + "\": " + why : std::move(why);
    };
    std::unique_ptr<FrameRenderer> renderer;
    std::unique_ptr<VideoWriter> writer;
    std::unique_ptr<EncodeBehind> encoder;
    std::optional<SoundMixer> mixer;
    // The part before and the part after, while they show beside the current one.
    std::unique_ptr<PartReader> tail, head;
    const auto encoderFailed = [&] { encoder->finish(result.error); };
    Rate rate;
    double fps = 0;
    int64_t all = 0;           // frames in the whole export, as far as is known
    double planned = 0;        // where the current part starts, in seconds of the export
    double unread = 0;         // seconds that clips turned out not to have
    std::string shortClip;     // where the most recent of those were missing
    double later = 0;          // the length of the parts after this one
    bool wantSound = false;
    const auto lasts = [](const ExportPart& p) { return p.end > 0 ? std::max(0.0, p.end - p.start) * 2 / (p.speed.start + p.speed.end) : 0; };
    for (const ExportPart& p : s.parts) later += lasts(p);
    const auto samplesAt = [&](int64_t frame) { return int64_t(double(frame) / fps * ClipReader::kAudioRate); };
    const auto samplesIn = [](double seconds) { return int64_t(std::llround(seconds * ClipReader::kAudioRate)); };

    for (size_t index = 0; index < s.parts.size(); ++index) {
        const ExportPart& part = s.parts[index];
        const ExportPart* following = index + 1 < s.parts.size() ? &s.parts[index + 1] : nullptr;
        later -= lasts(part);
        std::string why;
        const bool begun = head != nullptr;  // it has been showing beside the part before
        std::unique_ptr<PartReader> own = begun ? std::move(head) : PartReader::open(part, part.start, why);
        if (!own) return fail(part, why);
        const ClipInfo& info = *own->info;
        double& start = own->start;
        // From here on, times are watched time, unless they are said to be the clip's.
        const double end = own->watchedEnd, clipEnd = own->end;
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
        if (!renderer) {
            renderer = FrameRenderer::create(s.width, s.height, layoutFor(s.codec), surface, result.error);
            if (!renderer) return;
            WriterOptions options;
            options.codec = s.codec;
            options.width = s.width;
            options.height = s.height;
            options.fps = rate;
            options.bitRate = s.bitRate;
            options.sound = wantSound = s.sound && (lasting || info.hasAudio);
            options.sphere = s.sphere;
            options.web = s.web;
            options.encoder = s.encoder;
            writer = VideoWriter::open(file, options, result.error);
            if (!writer) return;
            result.encoder = writer->encoderName();
            encoder = std::make_unique<EncodeBehind>(*writer);
            mixer.emplace(*encoder, s.music);
        }
        // Some clips have sound a moment before the first picture. Begin with the picture, not with copies of it.
        if (!begun && own->next->time > start) {
            start = own->next->time;
            total = std::max<int64_t>(1, framesUntil(planned + end - start) - before);
        }
        all = std::max(before + total, framesUntil(planned + end - start + later));
        progress(result.frames, all, result.encoder);
        // Where in the clip the part's first frame falls: up to a frame after `start`, because frames are shared by all parts.
        const double offset = double(before) / fps - planned;
        const int64_t cut = samplesAt(before + total), beyond = part.out.both() ? samplesIn(part.out.half) : 0;
        if (begun) own->line.to = wantSound ? cut + beyond : 0;
        else own->begin(*mixer, start + offset, samplesAt(before), wantSound ? cut + beyond : 0);
        // The next part's sound may begin this early.
        const int64_t bound = following ? cut - (following->in.both() ? samplesIn(following->in.half) : 0) : cut;
        const auto send = [&] {
            // Where a clip has no sound, or no more of it, the rest goes on without.
            if (lasting) own->line.reached = std::max(own->line.reached, std::min(own->line.to, samplesAt(result.frames) - (info.hasAudio ? samplesIn(2) : 0)));
            int64_t until = std::min(own->line.reached, bound);
            if (tail) until = std::min(until, tail->line.reached);
            if (head) until = std::min(own->line.reached, head->line.reached);
            return !wantSound || mixer->flush(until);
        };
        QByteArray picture;
        int64_t n = 0;
        for (; n < total; ++n) {
            const double w = start + offset + double(n) / fps, t = own->pace.clip(w);  // t is the clip's
            // Never a frame from beyond the end: between two parts it would flash by.
            own->show(t, 1 / fps, clipEnd, *mixer, cancel);
            const Mix mix = mixAt(part.in, part.out, w - start, end - w);
            PartReader* neighbour = nullptr;
            double at = t;  // of the neighbour's clip
            if (mix.other > 0 && mix.ownOnTop && tail) {
                neighbour = tail.get();
                at = tail->pace.clip(tail->watchedEnd + w - start);
            } else if (mix.other > 0 && !mix.ownOnTop && following) {
                if (!head) {
                    head = PartReader::open(*following, following->start - following->in.half * following->speed.start, why);
                    if (!head) return fail(*following, why);
                    const double shift = double(before + total) / fps - (planned + end - start);
                    head->begin(*mixer, head->start + shift, cut, wantSound ? std::numeric_limits<int64_t>::max() : 0);
                }
                neighbour = head.get();
                at = head->pace.clip(head->start + w - end);
            }
            if (neighbour) neighbour->show(at, 1 / fps, std::numeric_limits<double>::infinity(), *mixer, cancel);
            if (cancel) {
                result.cancelled = true;
                return;
            }
            // The last picture has had its time. A clip's stated length also covers its sound, which often runs on.
            if (own->ended && t > own->now->time + 0.75 / info.fps) break;
            const Layer mine = own->layer(t, 1 / fps);
            const std::optional<Layer> other = neighbour ? std::optional(neighbour->layer(at, 1 / fps)) : std::nullopt;
            if (!renderer->draw(mine, other ? &*other : nullptr, mix.other > 0 && !other ? Mix{} : mix, s.overlays ? s.overlays(double(result.frames) / fps, {s.width, s.height}) : std::vector<Overlay>{}, picture, result.error)) return;
            if (!encoder->picture(std::move(picture))) return encoderFailed();
            progress(++result.frames, std::max(all, result.frames), result.encoder);
            // Sound is stored a little behind the pictures. Give up a second later, when there is simply none.
            if (tail && w > start + part.in.half) {
                if (tail->line.missing() > 0 && !tail->ended && w < start + part.in.half + 1) tail->advance(*mixer);
                else tail.reset();
            }
            if (!send()) return encoderFailed();
        }
        planned += end - start;
        if (n < total) {
            const double missing = double(total - n) / fps;
            unread += missing;
            if (missing > 0.5) shortClip = (several ? "\"" + nameOf(part.clip) + "\"" : "The clip") + " could only be read up to " + clockText(own->pace.clip(start + double(n) / fps));
            planned = double(result.frames) / fps;
            if (lasting && wantSound) own->line.to = samplesAt(result.frames);
            head.reset();  // it was brought in for another moment
        }
        const bool goesOn = part.out.both() && following && n == total;
        while (!goesOn && own->line.missing() > 0 && !own->ended && !cancel && own->next->time < clipEnd + 1.0 * part.speed.end) own->advance(*mixer);
        if (cancel) {
            result.cancelled = true;
            return;
        }
        // The next part's sound must start in the right place, also when this one has none.
        if (!goesOn && lasting) own->line.reached = std::max(own->line.reached, own->line.to);
        tail.reset();
        if (wantSound && !mixer->flush(goesOn ? std::min(own->line.reached, bound) : lasting ? std::min(own->line.to, n == total ? bound : own->line.to) : own->line.reached))
            return encoderFailed();
        if (goesOn) tail = std::move(own);
    }
    if (!encoder) {
        result.error = "There is nothing on the timeline to export.";
        return;
    }
    result.warning = s.warning;
    std::vector<std::string> notes;  // the same for every section, as a rule
    for (const ExportPart& p : s.parts)
        if (const std::string note = p.extraFrames ? p.extraFrames->note() : ""; !note.empty() && std::find(notes.begin(), notes.end(), note) == notes.end()) {
            result.warning += (result.warning.empty() ? "" : " ") + note;
            notes.push_back(note);
        }
    if (!shortClip.empty()) result.warning += (result.warning.empty() ? "" : " ") + shortClip + ", so the export is " + clockText(unread) + " shorter than expected.";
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

ExportResult runTask(const ExportTask& task, QOffscreenSurface* surface, const std::atomic<bool>& cancel, const ExportProgress& progress) {
    if (!task.finish) return task.steps.empty() ? ExportResult{} : runExport(task.steps.front(), surface, cancel, progress);
    ExportResult whole;
    std::error_code ec;
    if (!std::filesystem::create_directories(task.folder, ec)) {
        whole.error = "The folder could not be made. Choose another place.";
        return whole;
    }
    int64_t all = 0;
    std::vector<int64_t> lengths;
    for (const ExportSettings& s : task.steps) {
        double seconds = 0;
        for (const ExportPart& p : s.parts) seconds += std::max(0.0, p.end - p.start) * 2 / (p.speed.start + p.speed.end);
        lengths.push_back(std::max<int64_t>(1, std::llround(seconds * s.fps)));
        all += lengths.back();
    }
    std::vector<ExportResult> made;
    int64_t before = 0;
    for (size_t i = 0; i < task.steps.size(); ++i) {
        made.push_back(runExport(task.steps[i], surface, cancel, [&](int64_t done, int64_t total, const std::string& encoder) {
            // The last word belongs to finish().
            progress(std::min(all - 1, before + lengths[i] * done / std::max<int64_t>(1, total)), all, encoder);
        }));
        before += lengths[i];
        whole = made.back();
        if (!whole.ok) {
            if (!whole.cancelled && task.steps.size() > 1) whole.error = "\"" + nameOf(task.steps[i].output) + "\": " + whole.error;
            break;
        }
    }
    if (whole.ok) {
        whole = task.finish(made);
        for (const ExportResult& r : made) {
            whole.frames += r.frames;
            if (!r.warning.empty() && whole.warning.find(r.warning) == std::string::npos) whole.warning += (whole.warning.empty() ? "" : " ") + r.warning;
        }
    }
    if (whole.ok) progress(all, all, made.empty() ? "" : made.back().encoder);
    else std::filesystem::remove_all(task.folder, ec);  // it was new, so everything in it is ours
    return whole;
}

}  // namespace e360
