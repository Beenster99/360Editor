// Windows: checks that pictures handed over on the graphics card look the same as ones that went through memory.
// Works without a video decoder, on Windows' software Direct3D too.
#include "render/SphereView.h"

#include <QGuiApplication>
#include <QImage>
#include <QQuickWindow>
#include <QTest>
#include <cstdio>
#include <cstring>
#include <d3d11.h>
#include <wrl/client.h>

using namespace e360;

static int failures = 0;
static void check(bool ok, const char* what) {
    if (ok) return;
    ++failures;
    std::printf("FAIL %s\n", what);
}

static bool samePixels(const Picture& a, const Picture& b) {
    const size_t row = size_t(a.width()) * (a.tenBit() ? 2 : 1);
    if (!a.plane(0) || !b.plane(0) || a.tenBit() != b.tenBit()) return false;
    for (int p = 0; p < 2; ++p)
        for (int y = 0; y < a.height() / (p + 1); ++y)
            if (std::memcmp(a.plane(p) + ptrdiff_t(y) * a.stride(p), b.plane(p) + ptrdiff_t(y) * b.stride(p), row)) return false;
    return true;
}

// What this machine's Direct3D can share, to make sense of a failure.
static void describeSharing() {
    using Microsoft::WRL::ComPtr;
    for (const auto type : {D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP}) {
        ComPtr<ID3D11Device> device;
        const HRESULT made = D3D11CreateDevice(nullptr, type, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, nullptr);
        std::printf("Direct3D driver type %d: 0x%08lx\n", int(type), static_cast<unsigned long>(made));
        if (!device) continue;
        for (const auto format : {DXGI_FORMAT_NV12, DXGI_FORMAT_P010, DXGI_FORMAT_R16_UNORM}) {
            const UINT flags[] = {0, D3D11_RESOURCE_MISC_SHARED, D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX,
                                  D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX | D3D11_RESOURCE_MISC_SHARED_NTHANDLE};
            for (const UINT misc : flags) {
                D3D11_TEXTURE2D_DESC desc{256, 256, 1, 1, format, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, misc};
                ComPtr<ID3D11Texture2D> t;
                const HRESULT hr = device->CreateTexture2D(&desc, nullptr, &t);
                std::printf("  format %d, sharing 0x%03x: 0x%08lx\n", int(format), misc, static_cast<unsigned long>(hr));
            }
        }
    }
}

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    if (argc < 2) return 2;
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    describeSharing();
    std::string error;
    ReaderOptions plain, card;
    plain.hardware = card.hardware = false;
    card.keepOnCard = card.uploadSoftware = true;
    auto a = ClipReader::open(argv[1], plain, error), b = ClipReader::open(argv[1], card, error);
    if (!a || !b) return 1;
    auto clip = std::make_shared<const ClipInfo>(a->info());

    QQuickWindow window;
    window.resize(800, 450);
    auto* view = new SphereView(window.contentItem());
    view->setSize({800, 450});
    view->setYaw(70);  // both lenses in view
    window.show();
    if (!QTest::qWaitForWindowExposed(&window)) return 2;

    for (int i = 0; i < 30; ++i) {
        auto fa = a->next(), fb = b->next();
        if (!fa || !fb) return 1;
        check(!fa->picture[0]->gpu(), "system memory is the default");
        if (!fb->picture[0]->gpu()) {
            std::printf("not on the card: %s\n", b->cardProblem().c_str());
            check(false, "pictures are on the card");
            break;
        }
        check(fb->picture[0]->gpu() && fb->picture[1]->gpu(), "pictures are on the card");
        view->show(std::make_shared<Shown>(Shown{clip, *fa}));
        const QImage memory = window.grabWindow().convertToFormat(QImage::Format_RGB32);
        view->show(std::make_shared<Shown>(Shown{clip, *fb}));
        const QImage direct = window.grabWindow().convertToFormat(QImage::Format_RGB32);
        check(memory == direct, "both ways draw the same picture");
        check(memory.pixelColor(200, 200) != QColor(Qt::black), "something is drawn");
        if (i % 10 == 0) check(samePixels(*fa->picture[1], *fb->picture[1]), "fetching a picture back gives the same pixels");
    }
    std::printf("%d pictures direct, %d through memory\n", view->routes()->direct.load(), view->routes()->memory.load());
    check(view->routes()->direct == 60 && view->routes()->memory == 60, "each picture took the expected way");

    // Pictures outlive the reader that made them.
    auto kept = b->next();
    b.reset();
    view->show(std::make_shared<Shown>(Shown{clip, *kept}));
    window.grabWindow();
    check(view->routes()->direct == 62, "a picture outlives its reader");
    std::printf("%s\n", failures ? "FAILED" : "OK");
    return failures != 0;
}
