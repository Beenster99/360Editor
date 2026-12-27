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

// Windows' software Direct3D has no 10-bit video textures; graphics cards do.
static bool hasTenBit() {
    using Microsoft::WRL::ComPtr;
    ComPtr<ID3D11Device> device;
    if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device,
                                 nullptr, nullptr)))
        return false;
    UINT support = 0;
    return SUCCEEDED(device->CheckFormatSupport(DXGI_FORMAT_P010, &support)) && (support & D3D11_FORMAT_SUPPORT_TEXTURE2D);
}

static void compare(QQuickWindow& window, SphereView* view, const char* path, bool eightBit) {
    std::string error;
    ReaderOptions plain, card;
    plain.hardware = card.hardware = false;
    plain.eightBit = card.eightBit = eightBit;
    card.keepOnCard = card.uploadSoftware = true;
    auto a = ClipReader::open(path, plain, error), b = ClipReader::open(path, card, error);
    check(a && b, "the clip opens");
    if (!a || !b) return;
    auto clip = std::make_shared<const ClipInfo>(a->info());
    view->routes()->direct = view->routes()->memory = 0;

    for (int i = 0; i < 30; ++i) {
        auto fa = a->next(), fb = b->next();
        if (!fa || !fb) return check(false, "enough pictures");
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
    std::printf("%d bit: %d pictures direct, %d through memory\n", eightBit ? 8 : 10, view->routes()->direct.load(), view->routes()->memory.load());
    check(view->routes()->direct == 60 && view->routes()->memory == 60, "each picture took the expected way");

    // Pictures outlive the reader that made them.
    auto kept = b->next();
    b.reset();
    view->show(std::make_shared<Shown>(Shown{clip, *kept}));
    window.grabWindow();
    check(view->routes()->direct == 62, "a picture outlives its reader");
}

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    if (argc < 2) return 2;
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    QQuickWindow window;
    window.resize(800, 450);
    auto* view = new SphereView(window.contentItem());
    view->setSize({800, 450});
    view->setYaw(70);  // both lenses in view
    view->setJoin({false, false});  // it settles over a few pictures, and this compares exact pixels
    window.show();
    if (!QTest::qWaitForWindowExposed(&window)) return 2;

    compare(window, view, argv[1], true);
    if (hasTenBit()) compare(window, view, argv[1], false);
    else std::printf("10 bit not tested: this machine's Direct3D has no such textures\n");
    std::printf("%s\n", failures ? "FAILED" : "OK");
    return failures != 0;
}
