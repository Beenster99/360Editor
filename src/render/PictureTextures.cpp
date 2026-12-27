#include "render/PictureTextures.h"

#ifdef _WIN32
#include <d3d11_1.h>
#include <dxgi1_2.h>
#include <wrl/client.h>
#endif

#include <map>

namespace e360 {

#ifdef _WIN32
using Microsoft::WRL::ComPtr;

struct PictureTextures::Direct {
    struct Opened {
        ComPtr<ID3D11Texture2D> texture;
        ComPtr<IDXGIKeyedMutex> mutex;
    };
    ComPtr<ID3D11Device1> device;
    ComPtr<ID3D11DeviceContext> context;
    std::map<uint64_t, Opened> opened;  // the decoder's textures, by GpuPicture::id()
    ComPtr<ID3D11Texture2D> own;        // what is drawn; both planes look into it
    D3D11_TEXTURE2D_DESC desc{};
    bool broken = false;                // sharing failed, for instance because the screen is on another card
};

bool PictureTextures::loadDirect(const Picture& picture, bool& replaced) {
    const GpuPicture* gpu = picture.gpu();
    if (!gpu || m_rhi->backend() != QRhi::D3D11) return false;
    if (!m_direct) {
        m_direct = std::make_unique<Direct>();
        const auto* native = static_cast<const QRhiD3D11NativeHandles*>(m_rhi->nativeHandles());
        auto* device = static_cast<ID3D11Device*>(native->dev);
        m_direct->context = static_cast<ID3D11DeviceContext*>(native->context);
        if (FAILED(device->QueryInterface(IID_PPV_ARGS(&m_direct->device)))) m_direct->broken = true;
    }
    Direct& d = *m_direct;
    if (d.broken) return false;

    auto it = d.opened.find(gpu->id());
    if (it == d.opened.end()) {
        // A pool holds about a dozen textures. More means a clip was closed: let go of its memory.
        if (d.opened.size() >= 32) d.opened.clear();
        Direct::Opened o;
        const HRESULT hr = d.device->OpenSharedResource1(gpu->handle(), IID_PPV_ARGS(&o.texture));
        if (FAILED(hr) || FAILED(o.texture.As(&o.mutex))) {
            qWarning("pictures can't be shared with the screen (0x%08x); copying them through memory", unsigned(hr));
            d.broken = true;
            return false;
        }
        it = d.opened.emplace(gpu->id(), std::move(o)).first;
    }
    const Direct::Opened& from = it->second;

    const QSize full(picture.width(), picture.height());
    const bool ten = picture.tenBit();
    const DXGI_FORMAT format = ten ? DXGI_FORMAT_P010 : DXGI_FORMAT_NV12;
    if (!d.own || d.desc.Width != UINT(full.width()) || d.desc.Height != UINT(full.height()) || d.desc.Format != format) {
        d.desc = {};
        d.desc.Width = UINT(full.width());
        d.desc.Height = UINT(full.height());
        d.desc.MipLevels = d.desc.ArraySize = 1;
        d.desc.Format = format;
        d.desc.SampleDesc.Count = 1;
        d.desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        ComPtr<ID3D11Texture2D> own;
        if (FAILED(d.device->CreateTexture2D(&d.desc, nullptr, &own))) return false;
        // Direct3D picks the plane from the view's format: one channel is luma, two are colour.
        std::unique_ptr<QRhiTexture> planes[2] = {
            std::unique_ptr<QRhiTexture>(m_rhi->newTexture(ten ? QRhiTexture::R16 : QRhiTexture::R8, full)),
            std::unique_ptr<QRhiTexture>(m_rhi->newTexture(ten ? QRhiTexture::RG16 : QRhiTexture::RG8, full / 2))};
        for (auto& p : planes)
            if (!p->createFrom({quint64(quintptr(own.Get())), 0})) {
                d.own.Reset();
                d.broken = true;
                return false;
            }
        d.own = std::move(own);
        for (int i = 0; i < 2; ++i) m_plane[i] = std::move(planes[i]);
        replaced = true;
    }

    // Runs ahead of this frame's drawing, which Qt sends when the frame ends.
    if (from.mutex->AcquireSync(0, 100) != S_OK) return false;
    d.context->CopyResource(d.own.Get(), from.texture.Get());
    from.mutex->ReleaseSync(0);
    return true;
}
#else
struct PictureTextures::Direct {};
bool PictureTextures::loadDirect(const Picture&, bool&) { return false; }
#endif

PictureTextures::PictureTextures(QRhi* rhi) : m_rhi(rhi) {
    ensure(0, QRhiTexture::R8, QSize(16, 16));
    ensure(1, QRhiTexture::RG8, QSize(16, 16));
}
PictureTextures::~PictureTextures() = default;

bool PictureTextures::ensure(int i, QRhiTexture::Format format, QSize size) {
    auto& t = m_plane[i];
    if (t && t->pixelSize() == size && t->format() == format) return false;
    t.reset(m_rhi->newTexture(format, size));
    if (!t->create()) qWarning("a %dx%d video texture could not be created", size.width(), size.height());
    return true;
}

PictureTextures::Route PictureTextures::load(const Picture& pic, QRhiResourceUpdateBatch* batch, bool& replaced) {
    if (loadDirect(pic, replaced)) return Route::Direct;
    if (!pic.plane(0)) return Route::Failed;
#ifdef _WIN32
    // Textures that look into a Direct3D one can't be filled from memory.
    if (m_direct && m_direct->own) {
        for (auto& p : m_plane) p.reset();
        m_direct->own.Reset();
    }
#endif
    const QSize full(pic.width(), pic.height());
    const QSize sizes[2] = {full, {(full.width() + 1) / 2, (full.height() + 1) / 2}};
    const QRhiTexture::Format formats[2] = {pic.tenBit() ? QRhiTexture::R16 : QRhiTexture::R8,
                                            pic.tenBit() ? QRhiTexture::RG16 : QRhiTexture::RG8};
    for (int i = 0; i < 2; ++i) {
        replaced |= ensure(i, formats[i], sizes[i]);
        const quint32 stride = quint32(pic.stride(i));
        QRhiTextureSubresourceUploadDescription desc(pic.plane(i), stride * quint32(sizes[i].height()));
        desc.setDataStride(stride);
        desc.setSourceSize(sizes[i]);
        batch->uploadTexture(m_plane[i].get(), QRhiTextureUploadDescription({0, 0, desc}));
    }
    return Route::Memory;
}

}  // namespace e360
