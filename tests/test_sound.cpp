// Checks that sound keeps its place in the clip, and that the clock follows it. Needs no sound card.
#include "app/AudioOut.h"
#include "app/PlayClock.h"

#include <cstdio>

using namespace e360;

static int failures = 0;
static void check(bool ok, const char* what) {
    if (ok) return;
    ++failures;
    std::printf("FAIL %s\n", what);
}

static std::vector<int16_t> tone(int frames, int16_t value) { return std::vector<int16_t>(size_t(frames) * 2, value); }

static std::vector<int16_t> read(SoundQueue& q, int frames) {
    std::vector<int16_t> out(size_t(frames) * 2, -1);
    check(q.read(reinterpret_cast<char*>(out.data()), frames * 4) == frames * 4, "a read is always filled");
    return out;
}

static void queue() {
    SoundQueue q;
    q.open(QIODevice::ReadOnly | QIODevice::Unbuffered);
    q.moveTo(48000);
    q.append(50000, tone(3000, 1));   // starts late
    q.append(53010, tone(3000, 2));   // a rounding error: joins on
    q.append(60000, tone(3000, 3));   // a real gap
    auto a = read(q, 3000);
    check(a[1999 * 2] == 0 && a[2000 * 2] == 1, "late sound waits for its place");
    a = read(q, 3000);
    check(a[1999 * 2] == 1 && a[2000 * 2] == 2, "small timestamp errors are ignored");
    a = read(q, 7000);
    check(a[2000 * 2] == 0 && a[5999 * 2] == 0 && a[6000 * 2] == 3, "a gap is silent and shifts nothing");
    read(q, 10000);                   // runs dry, now at 71000
    q.append(63000, tone(20000, 4));  // arrives late
    a = read(q, 100);
    check(a[0] == 4 && q.position() == 71100, "after running dry it carries on in the right place");
    q.moveTo(61000);
    a = read(q, 100);
    check(a[0] == 3, "stepping back a little keeps the sound");
    q.append(70000, tone(20000, 5));  // overlaps what is there
    q.moveTo(82990);
    a = read(q, 20);
    check(a[9 * 2] == 4 && a[10 * 2] == 5, "overlaps are cut");
    for (int i = 0; i < 30; ++i) { q.append(90000 + i * 48000, tone(48000, int16_t(10 + i))); q.moveTo(90000 + i * 48000); }
    a = read(q, 10);
    check(a[0] == 39, "a long queue is trimmed correctly");
}

static void clockTest() {
    PlayClock c;
    c.start(5, 100, false);
    check(std::abs(c.at(101) - 6) < 1e-9, "without sound it is a plain clock");

    // A sound card that takes 0.2 s to start, reports every 10 ms and runs 0.1 % slow.
    c.start(5, 100, true);
    double worst = 0, last = 0, heard = 5;
    bool backwards = false;
    for (int i = 0; i < 60 * 250; ++i) {
        const double wall = 100 + i * 0.004, real = std::max(0.0, (wall - 100.2) * 0.999);
        heard = 5 + std::floor(real * 100) / 100;
        c.follow(heard, wall);
        const double t = c.at(wall);
        backwards |= t < last - 1e-3;
        last = t;
        worst = std::max(worst, std::abs(t - (5 + real)));
    }
    std::printf("clock was at most %.1f ms from the sound over a minute\n", worst * 1000);
    check(worst < 0.012, "the clock stays with the sound");
    check(!backwards, "the clock never runs back");

    c.start(5, 100, true);
    check(c.at(100.3) == 5, "waits for the sound card");
    check(c.at(101) > 5.9, "but not for ever");
    check(!c.follow(5.01, 102) && c.at(102) > 6.9, "sound that starts very late has to catch up with the picture");
    check(c.follow(c.at(102.01), 102.01), "and then the two carry on together");
}

int main() {
    queue();
    clockTest();
    std::printf("%s\n", failures ? "FAILED" : "OK");
    return failures != 0;
}
