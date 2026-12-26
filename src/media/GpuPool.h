// Hands decoded pictures from the decoder to whoever draws them without leaving the graphics card.
// The decoder and the screen use separate Direct3D devices, so neither waits for the other's lock;
// pictures cross over in shared textures. Only does anything on Windows.
#pragma once

#include <cstdint>
#include <memory>
#include <string>

struct AVFrame;

namespace e360 {

// One NV12 or P010 texture any Direct3D 11 device on the same card can open. Goes back to its pool when dropped.
//
// To read it: OpenSharedResource1(handle), then AcquireSync(0), copy it out, ReleaseSync(0).
// Hold the mutex only for the copy: the decoder waits for it before reusing the texture.
class GpuPicture {
public:
    ~GpuPicture();
    GpuPicture(const GpuPicture&) = delete;
    GpuPicture& operator=(const GpuPicture&) = delete;

    uint64_t id() const;    // never reused, so an opened texture can be remembered by it
    void* handle() const;   // NT handle; valid while this object lives
    AVFrame* download() const;  // a new frame in system memory, or nullptr. Slow: about 10 ms at 8K.

private:
    friend class GpuPool;
    GpuPicture();
    struct Impl;
    std::unique_ptr<Impl> d;
};

class GpuPool : public std::enable_shared_from_this<GpuPool> {
public:
    // `d3d11Device` is the decoder's ID3D11Device. With nullptr the pool makes its own, for tests.
    // Returns nullptr where this isn't possible.
    static std::shared_ptr<GpuPool> create(void* d3d11Device);
    ~GpuPool();

    // Copies a picture straight from the decoder (AV_PIX_FMT_D3D11), or from memory (NV12 or P010).
    // Returns nullptr if it can't; the caller then uses system memory.
    std::shared_ptr<const GpuPicture> copy(const AVFrame* in);
    // Why the last copy() failed, for diagnostics. Empty if it didn't. Same thread as copy().
    const std::string& problem() const;

private:
    friend class GpuPicture;
    GpuPool();
    struct Impl;
    std::unique_ptr<Impl> d;
};

}  // namespace e360
