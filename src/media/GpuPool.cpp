#include "media/GpuPool.h"

extern "C" {
#include <libavutil/frame.h>
#include <libavutil/hwcontext.h>
}

#ifdef _WIN32

#include <d3d11_1.h>
#include <d3d11_4.h>
#include <dxgi1_2.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace e360 {
namespace {

constexpr DWORD kLockWaitMs = 2000;

struct SharedTexture {
    uint64_t id = 0;
    D3D11_TEXTURE2D_DESC desc{};
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<IDXGIKeyedMutex> mutex;
    HANDLE handle = nullptr;
    ~SharedTexture() {
        if (handle) CloseHandle(handle);
    }
};

// AcquireSync reports a timeout with a success code, so only S_OK counts.
struct Locked {
    explicit Locked(IDXGIKeyedMutex* m) : mutex(m), ok(m->AcquireSync(0, kLockWaitMs) == S_OK) {}
    ~Locked() {
        if (ok) mutex->ReleaseSync(0);
    }
    IDXGIKeyedMutex* mutex;
    bool ok;
};

}  // namespace

struct GpuPool::Impl {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    std::string problem;
    std::mutex mutex;  // guards what follows
    std::vector<std::unique_ptr<SharedTexture>> idle;
    ComPtr<ID3D11Texture2D> staging;

    std::unique_ptr<SharedTexture> take(UINT width, UINT height, DXGI_FORMAT format) {
        {
            std::lock_guard lock(mutex);
            // A pool serves one clip, so textures of another size belong to nothing any more.
            std::erase_if(idle, [&](const auto& t) {
                return t->desc.Width != width || t->desc.Height != height || t->desc.Format != format;
            });
            if (!idle.empty()) {
                // The one idle longest: nobody is still copying from it.
                auto t = std::move(idle.front());
                idle.erase(idle.begin());
                return t;
            }
        }
        auto t = std::make_unique<SharedTexture>();
        t->desc.Width = width;
        t->desc.Height = height;
        t->desc.MipLevels = t->desc.ArraySize = 1;
        t->desc.Format = format;
        t->desc.SampleDesc.Count = 1;
        t->desc.Usage = D3D11_USAGE_DEFAULT;
        t->desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        t->desc.MiscFlags = D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX | D3D11_RESOURCE_MISC_SHARED_NTHANDLE;
        const auto failed = [&](const char* step, HRESULT hr) {
            if (SUCCEEDED(hr)) return false;
            char text[96];
            std::snprintf(text, sizeof text, "%s failed (0x%08lx)", step, static_cast<unsigned long>(hr));
            problem = text;
            return true;
        };
        ComPtr<IDXGIResource1> resource;
        if (failed("creating a shared texture", device->CreateTexture2D(&t->desc, nullptr, &t->texture)) ||
            failed("getting its lock", t->texture.As(&t->mutex)) ||
            failed("getting its resource", t->texture.As(&resource)) ||
            failed("sharing it", resource->CreateSharedHandle(nullptr, DXGI_SHARED_RESOURCE_READ | DXGI_SHARED_RESOURCE_WRITE,
                                                              nullptr, &t->handle)))
            return nullptr;
        static std::atomic<uint64_t> nextId{1};
        t->id = nextId++;
        return t;
    }
};

struct GpuPicture::Impl {
    std::shared_ptr<GpuPool> pool;
    std::unique_ptr<SharedTexture> texture;
};

GpuPicture::GpuPicture() : d(std::make_unique<Impl>()) {}
GpuPicture::~GpuPicture() {
    std::lock_guard lock(d->pool->d->mutex);
    d->pool->d->idle.push_back(std::move(d->texture));
}
uint64_t GpuPicture::id() const { return d->texture->id; }
void* GpuPicture::handle() const { return d->texture->handle; }

AVFrame* GpuPicture::download() const {
    GpuPool::Impl& p = *d->pool->d;
    const SharedTexture& t = *d->texture;
    std::lock_guard lock(p.mutex);
    D3D11_TEXTURE2D_DESC have{};
    if (p.staging) p.staging->GetDesc(&have);
    if (have.Width != t.desc.Width || have.Height != t.desc.Height || have.Format != t.desc.Format) {
        D3D11_TEXTURE2D_DESC want = t.desc;
        want.Usage = D3D11_USAGE_STAGING;
        want.BindFlags = want.MiscFlags = 0;
        want.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        p.staging.Reset();
        if (FAILED(p.device->CreateTexture2D(&want, nullptr, &p.staging))) return nullptr;
    }
    {
        const Locked held(t.mutex.Get());
        if (!held.ok) return nullptr;
        p.context->CopyResource(p.staging.Get(), t.texture.Get());
    }
    D3D11_MAPPED_SUBRESOURCE map{};
    if (FAILED(p.context->Map(p.staging.Get(), 0, D3D11_MAP_READ, 0, &map))) return nullptr;
    AVFrame* out = av_frame_alloc();
    const bool ten = t.desc.Format == DXGI_FORMAT_P010;
    out->format = ten ? AV_PIX_FMT_P010LE : AV_PIX_FMT_NV12;
    out->width = int(t.desc.Width);
    out->height = int(t.desc.Height);
    if (av_frame_get_buffer(out, 0) >= 0) {
        const auto* from = static_cast<const uint8_t*>(map.pData);
        const size_t row = size_t(t.desc.Width) * (ten ? 2 : 1);
        for (UINT y = 0; y < t.desc.Height; ++y)
            std::memcpy(out->data[0] + ptrdiff_t(y) * out->linesize[0], from + size_t(y) * map.RowPitch, row);
        from += size_t(t.desc.Height) * map.RowPitch;
        for (UINT y = 0; y < t.desc.Height / 2; ++y)
            std::memcpy(out->data[1] + ptrdiff_t(y) * out->linesize[1], from + size_t(y) * map.RowPitch, row);
    } else {
        av_frame_free(&out);
    }
    p.context->Unmap(p.staging.Get(), 0);
    return out;
}

GpuPool::GpuPool() : d(std::make_unique<Impl>()) {}
GpuPool::~GpuPool() = default;
const std::string& GpuPool::problem() const { return d->problem; }

std::shared_ptr<GpuPool> GpuPool::create(void* d3d11Device) {
    std::shared_ptr<GpuPool> pool(new GpuPool);
    Impl& d = *pool->d;
    d.device = static_cast<ID3D11Device*>(d3d11Device);
    if (!d.device) {
        for (const auto type : {D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP})
            if (SUCCEEDED(D3D11CreateDevice(nullptr, type, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &d.device,
                                            nullptr, nullptr)))
                break;
        if (!d.device) return nullptr;
    }
    d.device->GetImmediateContext(&d.context);
    // Pictures may be downloaded on another thread while the decoder is busy.
    ComPtr<ID3D11Multithread> threads;
    if (FAILED(d.context.As(&threads))) return nullptr;
    threads->SetMultithreadProtected(TRUE);
    return pool;
}

std::shared_ptr<const GpuPicture> GpuPool::copy(const AVFrame* in) {
    d->problem = "the picture format can't be shared";
    int format = in->format;
    if (format == AV_PIX_FMT_D3D11) {
        if (!in->hw_frames_ctx) return nullptr;
        format = reinterpret_cast<const AVHWFramesContext*>(in->hw_frames_ctx->data)->sw_format;
    }
    if (format != AV_PIX_FMT_NV12 && format != AV_PIX_FMT_P010LE) return nullptr;
    // These formats store colour for pairs of pixels, so Direct3D only takes even sizes.
    if (in->width <= 0 || in->height <= 0 || in->width % 2 || in->height % 2) return nullptr;
    const bool ten = format == AV_PIX_FMT_P010LE;
    auto t = d->take(UINT(in->width), UINT(in->height), ten ? DXGI_FORMAT_P010 : DXGI_FORMAT_NV12);
    if (!t) return nullptr;

    if (in->format == AV_PIX_FMT_D3D11) {
        const Locked held(t->mutex.Get());
        if (!held.ok) {
            d->problem = "locking a shared texture timed out";
            return nullptr;
        }
        // The decoder's texture is larger than the picture: it is padded to whole coding blocks.
        const UINT x = UINT(in->crop_left) & ~1u, y = UINT(in->crop_top) & ~1u;
        const D3D11_BOX box{x, y, 0, x + UINT(in->width), y + UINT(in->height), 1};
        d->context->CopySubresourceRegion(t->texture.Get(), 0, 0, 0, 0, reinterpret_cast<ID3D11Texture2D*>(in->data[0]),
                                          UINT(reinterpret_cast<intptr_t>(in->data[1])), &box);
    } else {
        const size_t row = size_t(in->width) * (ten ? 2 : 1);
        std::vector<uint8_t> packed(row * size_t(in->height) * 3 / 2);
        for (int y = 0; y < in->height; ++y)
            std::memcpy(packed.data() + row * size_t(y), in->data[0] + ptrdiff_t(y) * in->linesize[0], row);
        for (int y = 0; y < in->height / 2; ++y)
            std::memcpy(packed.data() + row * size_t(in->height + y), in->data[1] + ptrdiff_t(y) * in->linesize[1], row);
        const Locked held(t->mutex.Get());
        if (!held.ok) {
            d->problem = "locking a shared texture timed out";
            return nullptr;
        }
        d->context->UpdateSubresource(t->texture.Get(), 0, nullptr, packed.data(), UINT(row), 0);
    }
    d->context->Flush();

    d->problem.clear();
    std::shared_ptr<GpuPicture> out(new GpuPicture);
    out->d->pool = shared_from_this();
    out->d->texture = std::move(t);
    return out;
}

}  // namespace e360

#else

namespace e360 {

struct GpuPicture::Impl {};
GpuPicture::GpuPicture() = default;
GpuPicture::~GpuPicture() = default;
uint64_t GpuPicture::id() const { return 0; }
void* GpuPicture::handle() const { return nullptr; }
AVFrame* GpuPicture::download() const { return nullptr; }

struct GpuPool::Impl { std::string problem; };
GpuPool::GpuPool() = default;
GpuPool::~GpuPool() = default;
const std::string& GpuPool::problem() const { return d->problem; }
std::shared_ptr<GpuPool> GpuPool::create(void*) { return nullptr; }
std::shared_ptr<const GpuPicture> GpuPool::copy(const AVFrame*) { return nullptr; }

}  // namespace e360

#endif
