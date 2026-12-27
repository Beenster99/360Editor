#include "light/LightCopy.h"

#include "export/VideoWriter.h"
#include "render/PictureTextures.h"

#include <QCoreApplication>
#include <QFile>
#include <QMatrix4x4>
#include <QOffscreenSurface>
#include <QThread>
#include <algorithm>
#include <cmath>
#include <deque>
#include <rhi/qrhi.h>

namespace e360 {
namespace {

QShader loadShader(const char* name) {
    QFile f(QString::fromLatin1(name));
    if (!f.open(QIODevice::ReadOnly)) qFatal("missing shader %s", name);
    return QShader::fromSerialized(f.readAll());
}

// Draws the small pictures on the graphics card, where the large ones already are.
class Shrinker {
public:
    // `size` is that of one small picture.
    static std::unique_ptr<Shrinker> create(int pictures, QSize size, PixelLayout layout, QOffscreenSurface* surface) {
        std::unique_ptr<Shrinker> s(new Shrinker);
        s->m_size = size;
        s->m_pictures = pictures;
        s->m_layout = layout;
#ifdef Q_OS_WIN
        Q_UNUSED(surface);
        QRhiD3D11InitParams params;
        s->m_rhi.reset(QRhi::create(QRhi::D3D11, &params));
#else
        QRhiGles2InitParams params;
        params.fallbackSurface = surface;
        params.format.setVersion(3, 3);  // see FrameRenderer
        params.format.setProfile(QSurfaceFormat::CoreProfile);
        s->m_rhi.reset(QRhi::create(QRhi::OpenGLES2, &params));
#endif
        return s->m_rhi && s->init() ? std::move(s) : nullptr;
    }

    bool draw(const FrameSet& frame, QByteArray& pixels) {
        QRhiCommandBuffer* cb = nullptr;
        if (m_rhi->beginOffscreenFrame(&cb) != QRhi::FrameOpSuccess) return false;
        QRhiResourceUpdateBatch* batch = m_rhi->nextResourceUpdateBatch();
        bool loaded = true, replaced = !m_pipeline;
        for (int i = 0; i < m_pictures; ++i) {
            const auto route = m_textures[i]->load(*frame.picture[i], batch, replaced);
            loaded &= route != PictureTextures::Route::Failed;
            m_direct += route == PictureTextures::Route::Direct;
        }
        if (!loaded || (replaced && !bind())) {
            batch->release();
            m_rhi->endOffscreenFrame();
            return false;
        }
        const QMatrix4x4 correction = m_rhi->clipSpaceCorrMatrix();
        batch->updateDynamicBuffer(m_clip.get(), 0, 64, correction.constData());
        const qint32 info[4] = {m_layout == PixelLayout::P010, frame.picture[0]->tenBit(), m_size.width(), m_size.height()};
        batch->updateDynamicBuffer(m_info.get(), 0, sizeof info, info);
        const QSize s = m_target->pixelSize();
        cb->beginPass(m_target.get(), Qt::black, {1.0f, 0}, batch);
        cb->setGraphicsPipeline(m_pipeline.get());
        cb->setViewport({0, 0, float(s.width()), float(s.height())});
        cb->setShaderResources();
        cb->draw(3);
        cb->endPass();
        QRhiReadbackResult result;
        QRhiResourceUpdateBatch* read = m_rhi->nextResourceUpdateBatch();
        read->readBackTexture(QRhiReadbackDescription(m_texture.get()), &result);
        cb->resourceUpdate(read);
        // Waits for the graphics card, so the read-back is complete afterwards.
        if (m_rhi->endOffscreenFrame() != QRhi::FrameOpSuccess) return false;
        if (result.data.size() != pictureBytes(m_layout, m_size.width() * m_pictures, m_size.height())) return false;
        pixels = std::move(result.data);
        return true;
    }
    int64_t direct() const { return m_direct; }

private:
    bool init() {
        const auto linear = QRhiSampler::Linear;
        const auto clamp = QRhiSampler::ClampToEdge;
        m_smooth.reset(m_rhi->newSampler(linear, linear, QRhiSampler::None, clamp, clamp));
        m_clip.reset(m_rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, 64));
        m_info.reset(m_rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, 16));
        const int wide = m_size.width() * m_pictures * (m_layout == PixelLayout::P010 ? 2 : 1);
        m_texture.reset(m_rhi->newTexture(QRhiTexture::R8, {wide, m_size.height() * 3 / 2}, 1, QRhiTexture::RenderTarget | QRhiTexture::UsedAsTransferSource));
        if (!m_smooth->create() || !m_clip->create() || !m_info->create() || !m_texture->create()) return false;
        m_target.reset(m_rhi->newTextureRenderTarget({QRhiColorAttachment(m_texture.get())}));
        m_pass.reset(m_target->newCompatibleRenderPassDescriptor());
        m_target->setRenderPassDescriptor(m_pass.get());
        for (auto& t : m_textures) t = std::make_unique<PictureTextures>(m_rhi.get());
        return m_target->create();
    }

    bool bind() {
        using B = QRhiShaderResourceBinding;
        const auto fragment = B::FragmentStage;
        m_bindings.reset(m_rhi->newShaderResourceBindings());
        m_bindings->setBindings({B::uniformBuffer(0, B::VertexStage, m_clip.get()), B::uniformBuffer(1, fragment, m_info.get()),
                                 B::sampledTexture(2, fragment, m_textures[0]->luma(), m_smooth.get()), B::sampledTexture(3, fragment, m_textures[0]->chroma(), m_smooth.get()),
                                 B::sampledTexture(4, fragment, m_textures[1]->luma(), m_smooth.get()), B::sampledTexture(5, fragment, m_textures[1]->chroma(), m_smooth.get())});
        m_pipeline.reset(m_rhi->newGraphicsPipeline());
        m_pipeline->setShaderStages({{QRhiShaderStage::Vertex, loadShader(":/e360/view.vert.qsb")}, {QRhiShaderStage::Fragment, loadShader(":/e360/shrink.frag.qsb")}});
        m_pipeline->setVertexInputLayout({});
        m_pipeline->setShaderResourceBindings(m_bindings.get());
        m_pipeline->setRenderPassDescriptor(m_pass.get());
        return m_bindings->create() && m_pipeline->create();
    }

    std::unique_ptr<QRhi> m_rhi;  // first, so it outlives everything made from it
    QSize m_size;
    int m_pictures = 1;
    PixelLayout m_layout = PixelLayout::Nv12;
    std::unique_ptr<QRhiSampler> m_smooth;
    std::unique_ptr<QRhiBuffer> m_clip, m_info;
    std::unique_ptr<QRhiTexture> m_texture;
    std::unique_ptr<QRhiTextureRenderTarget> m_target;
    std::unique_ptr<QRhiRenderPassDescriptor> m_pass;
    std::unique_ptr<PictureTextures> m_textures[2];
    std::unique_ptr<QRhiShaderResourceBindings> m_bindings;
    std::unique_ptr<QRhiGraphicsPipeline> m_pipeline;
    int64_t m_direct = 0;
};

// Hands things from one thread to the next, with a few waiting in between.
template <class T> class Handoff {
public:
    // False when the other side has given up.
    bool put(T item) {
        std::unique_lock lock(m_mutex);
        m_wake.wait(lock, [&] { return m_closed || m_items.size() < 4; });
        if (m_closed) return false;
        m_items.push_back(std::move(item));
        m_wake.notify_all();
        return true;
    }
    // Empty when there will be no more.
    std::optional<T> take() {
        std::unique_lock lock(m_mutex);
        m_wake.wait(lock, [&] { return m_closed || !m_items.empty(); });
        if (m_items.empty()) return {};
        T item = std::move(m_items.front());
        m_items.pop_front();
        m_wake.notify_all();
        return item;
    }
    // What waits can still be taken, unless it is dropped.
    void close(bool drop = false) {
        std::lock_guard lock(m_mutex);
        m_closed = true;
        if (drop) m_items.clear();
        m_wake.notify_all();
    }

private:
    std::mutex m_mutex;
    std::condition_variable m_wake;
    std::deque<T> m_items;
    bool m_closed = false;
};

// Puts the clip's sound at its own times, counted from the start of the clip, with silence where there is none.
class SoundLine {
public:
    std::vector<int16_t> place(std::vector<int16_t> samples, double time) {
        if (samples.empty()) return samples;
        const auto at = int64_t(std::llround(time * ClipReader::kAudioRate));
        const int64_t gap = at - m_end;
        if (std::abs(gap) > ClipReader::kAudioRate / 50 || m_end == 0) {  // less is rounding in the file's time stamps
            if (gap > 0) samples.insert(samples.begin(), size_t(std::min<int64_t>(gap, ClipReader::kAudioRate * 3600LL)) * 2, 0);
            else samples.erase(samples.begin(), samples.begin() + ptrdiff_t(std::min(size_t(-gap) * 2, samples.size())));
        }
        m_end += int64_t(samples.size() / 2);
        return samples;
    }

private:
    int64_t m_end = 0;
};

struct Work {
    QByteArray picture;  // may be empty at the end, when there is only sound left
    double time = 0;
    std::vector<int16_t> sound;
};

struct Read {
    std::optional<FrameSet> frame;
    std::vector<int16_t> sound;
    double soundTime = 0;
};

void copyTo(const std::filesystem::path& file, const std::filesystem::path& clip, QOffscreenSurface* surface, WorkGate& gate,
            const std::function<void(double)>& progress, const std::string& encoder, LightCopyResult& result) {
    ReaderOptions how;
    how.keepOnCard = true;
    const auto reader = ClipReader::open(clip, how, result.error);
    if (!reader) return;
    const ClipInfo info = reader->info();
    const int pictures = info.sphere && !info.sphere->sideBySide ? 2 : 1;

    Handoff<Read> decoded;
    const std::unique_ptr<QThread> decoding(QThread::create([&] {
        for (bool more = true; more;) {
            Read r;
            r.frame = reader->next();
            r.sound = reader->takeAudio(r.soundTime);
            more = r.frame.has_value();
            if (!decoded.put(std::move(r))) return;
        }
        decoded.close();
    }));
    struct Finish {
        Handoff<Read>& queue;
        QThread& thread;
        ~Finish() {
            queue.close(true);
            thread.wait();
        }
    } const finishReading{decoded, *decoding};
    decoding->start(QThread::LowPriority);

    std::optional<Read> read = decoded.take();
    if (!read || !read->frame) {
        result.error = "No pictures could be read from the clip.";
        return;
    }
    const Picture& first = *read->frame->picture[0];
    const QSize small((first.width() / 2) & ~1, (first.height() / 2) & ~1);
    if (small.isEmpty()) {
        result.error = "The clip is too small for a light copy.";
        return;
    }

    // 10 bits stay 10 bits where the card can do that, so that log footage looks the same.
    std::vector<VideoCodec> codecs{VideoCodec::H265, VideoCodec::H264};
    if (first.tenBit() && encoder.empty()) codecs.insert(codecs.begin(), VideoCodec::H265Ten);
    WriterOptions options;
    options.width = small.width() * pictures;
    options.height = small.height();
    options.fps = exactRate(info.fps);
    options.bitRate = lightCopyBytes(pixelsOf(info), info.fps, 1) * 8;
    options.sound = info.hasAudio;
    options.encoder = encoder;
    options.ownTimes = true;
    std::unique_ptr<VideoWriter> writer;
    for (const VideoCodec codec : codecs) {
        options.codec = codec;
        if ((writer = VideoWriter::open(file, options, result.error))) break;
    }
    if (!writer) {
        // Rather than what is wrong with the last one tried. Anything else is about the file.
        if (result.error.starts_with("This PC")) result.error = "This PC has no video encoder for light copies. Update the graphics driver and try again.";
        return;
    }
    result.error.clear();
    result.encoder = writer->encoderName();
    const auto shrinker = Shrinker::create(pictures, small, layoutFor(options.codec), surface);
    if (!shrinker) {
        result.error = "The graphics card could not make room for a light copy. Close other programs that use it and try again.";
        return;
    }

    Handoff<Work> drawn;
    std::string writing;  // what went wrong there; read only after the thread has ended
    const std::unique_ptr<QThread> encoding(QThread::create([&] {
        while (const auto w = drawn.take()) {
            if ((!w->picture.isEmpty() && !writer->writePicture(reinterpret_cast<const uint8_t*>(w->picture.constData()), writing, w->time)) ||
                (!w->sound.empty() && !writer->writeSound(w->sound.data(), w->sound.size() / 2, writing))) {
                drawn.close(true);
                return;
            }
        }
    }));
    encoding->start(QThread::LowPriority);

    SoundLine sound;
    for (; read; read = decoded.take()) {
        if (!gate.pass()) {
            result.stopped = true;
            break;
        }
        Work w;
        w.sound = sound.place(std::move(read->sound), read->soundTime);
        if (read->frame) {
            w.time = read->frame->time;
            if (!shrinker->draw(*read->frame, w.picture)) {
                result.error = "The graphics card stopped responding while the light copy was made.";
                break;
            }
            ++result.frames;
            if (info.duration > 0) progress(std::clamp(w.time / info.duration, 0.0, 1.0));
        }
        if (!drawn.put(std::move(w))) break;
    }
    drawn.close(result.stopped || !result.error.empty());
    encoding->wait();
    if (result.error.empty()) result.error = writing;
    if (result.stopped || !result.error.empty()) return;
    result.direct = shrinker->direct();
    result.ok = writer->finish(result.error);
}

}  // namespace

void WorkGate::set(bool& what, bool on) {
    std::lock_guard lock(m_mutex);
    what = on;
    m_wake.notify_all();
}
bool WorkGate::stopped() const {
    std::lock_guard lock(m_mutex);
    return m_stopped;
}
bool WorkGate::pass() {
    std::unique_lock lock(m_mutex);
    m_wake.wait(lock, [&] { return m_stopped || !m_held; });
    return !m_stopped;
}

int64_t pixelsOf(const ClipInfo& c) { return int64_t(c.width) * c.height * (c.sphere && !c.sphere->sideBySide ? 2 : 1); }

int64_t lightCopyBytes(int64_t pixels, double fps, double seconds) {
    // A quarter of the pixels. Pictures at high rates differ less, so twice as many need fewer than twice the bits.
    constexpr double kBits = 0.07;
    const double bits = double(pixels) / 4 * std::pow(std::max(1.0, fps) / 30, 0.75) * 30 * kBits;
    return int64_t(std::clamp(bits, 2e6, 80e6) * seconds / 8);
}

LightCopyResult makeLightCopy(const std::filesystem::path& clip, const std::filesystem::path& copy, QOffscreenSurface* surface,
                              WorkGate& gate, const std::function<void(double)>& progress, const std::string& encoder) {
    LightCopyResult result;
    // Another window may be making the same one.
    auto part = copy;
    part += "." + std::to_string(QCoreApplication::applicationPid()) + ".part";
    copyTo(part, clip, surface, gate, progress, encoder, result);
    std::error_code ec;
    if (result.ok) {
        std::filesystem::rename(part, copy, ec);
        if (ec && !std::filesystem::exists(copy)) {
            result.ok = false;
            result.error = "The light copy could not be given its name.";
        }
    }
    std::filesystem::remove(part, ec);  // nothing there when all went well
    return result;
}

}  // namespace e360
