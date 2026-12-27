// Checks that sound keeps its place in the clip, and that the clock follows it. Needs no sound card.
#include "media/SoundPacer.h"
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

static void speeds() {
    for (const Speed s : {Speed{2, 2}, Speed{0.25, 0.25}, Speed{1, 4}, Speed{3, 0.5}}) {
        const Pace p(5, 9, s);
        const double lasts = p.watched(9) - 5;
        check(std::abs(lasts - 8 / (s.start + s.end)) < 1e-9 && p.watched(5) == 5, "how long a section lasts");
        double worst = 0, last = p.watched(3);
        bool forward = true;
        for (double t = 3; t < 12; t += 0.01) {
            worst = std::max(worst, std::abs(p.clip(p.watched(t)) - t));
            forward &= t == 3 || p.watched(t) > last;
            last = p.watched(t);
        }
        check(worst < 1e-9 && forward, "there and back again");
        check(std::abs(p.speedAt(5) - s.start) < 1e-9 && std::abs(p.speedAt(9) - s.end) < 1e-9, "its speed at both ends");
        // Half way in time, the speed is half way too.
        check(std::abs(p.speedAt(p.clip(5 + lasts / 2)) - (s.start + s.end) / 2) < 1e-9, "changes evenly");

        // A tone that comes in at 7 s of the clip keeps its pitch and comes in when it should.
        SoundPacer pacer(p);
        std::vector<int16_t> out;
        double first = -1, expected = -1;
        for (int64_t at = 5 * 48000; at < 9 * 48000 + 9600; at += 1024) {
            std::vector<int16_t> in;
            for (int64_t i = at; i < at + 1024; ++i)
                for (int c = 0; c < 2; ++c) in.push_back(int16_t(i < 7 * 48000 ? 0 : 10000 * std::sin(double(i) * 2 * M_PI * 440 / 48000)));
            double time = double(at) / 48000;
            const auto more = pacer.pace(in, time);
            if (first < 0 && !more.empty()) first = expected = time;
            check(more.empty() || std::abs(time - expected) < 1e-6, "no gaps");
            if (!more.empty()) expected = time + double(more.size() / 2) / 48000;
            out.insert(out.end(), more.begin(), more.end());
        }
        check(std::abs(first - 5) < 1e-6 && expected >= 5 + lasts - 0.001, "as long as its pictures");
        size_t begins = 0;
        while (begins < out.size() / 2 && std::abs(int(out[begins * 2])) < 2000) ++begins;
        check(std::abs(double(begins) / 48000 - (p.watched(7) - 5)) < 0.025 / std::min(1.0, p.speedAt(7)), "comes in at the right moment");
        const auto end = size_t(lasts * 48000);
        int crossings = 0;
        double power = 0;
        for (size_t i = begins + 2000; i + 1 < end; ++i) crossings += out[i * 2] < 0 && out[i * 2 + 2] >= 0, power += double(out[i * 2]) * out[i * 2];
        const double seconds = double(end - begins - 2000) / 48000;
        std::printf("%g to %g times: %.1f Hz, loudness %.0f\n", s.start, s.end, crossings / seconds, std::sqrt(power / (seconds * 48000)));
        check(std::abs(crossings / seconds - 440) < 8, "keeps its pitch");
        check(std::sqrt(power / (seconds * 48000)) > 6300, "keeps its loudness");
    }
}

int main() {
    speeds();
    queue();
    clockTest();
    std::printf("%s\n", failures ? "FAILED" : "OK");
    return failures != 0;
}
