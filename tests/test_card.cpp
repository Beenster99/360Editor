// Windows: checks that pictures handed over on the graphics card look the same as ones that went through memory.
// Works without a video decoder, on Windows' software Direct3D too.
#include "render/SphereView.h"

#include <QGuiApplication>
#include <QImage>
#include <QQuickWindow>
#include <QTest>
#include <cstdio>
#include <cstring>
#include <deque>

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

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    if (argc < 2) return 2;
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
