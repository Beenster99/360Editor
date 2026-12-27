// Makes a light copy of a clip: the same pictures at half the width and height, both lenses side by side, with the clip's
// own times and sound. It plays and scrubs with about a quarter of the work. ClipReader reads one with
// ReaderOptions::lightOf. Blocks, so run it on its own thread.
#pragma once

#include "media/ClipReader.h"

#include <condition_variable>
#include <functional>
#include <mutex>

class QOffscreenSurface;

namespace e360 {

// Lets other threads stop the work, or hold it while the graphics card is wanted elsewhere.
class WorkGate {
public:
    void stop() { set(m_stopped, true); }
    void hold(bool on) { set(m_held, on); }
    bool stopped() const;
    bool pass();  // waits while held. False once stopped.

private:
    void set(bool& what, bool on);
    mutable std::mutex m_mutex;
    std::condition_variable m_wake;
    bool m_held = false, m_stopped = false;
};

struct LightCopyResult {
    bool ok = false;
    bool stopped = false;
    std::string error;    // fit to show a person
    std::string encoder;  // what did the encoding
    int64_t frames = 0;
    int64_t direct = 0;   // of its pictures, how many never left the graphics card
};

// The pixels of one moment of the clip, over both lenses.
int64_t pixelsOf(const ClipInfo& clip);
// About how large the copy will be.
int64_t lightCopyBytes(int64_t pixels, double fps, double seconds);

// Writes to a temporary name and renames at the end, so a file with the final name is always complete. `surface` and `encoder` are
// as for FrameRenderer and WriterOptions. `progress` gets how far it is, from 0 to 1.
LightCopyResult makeLightCopy(const std::filesystem::path& clip, const std::filesystem::path& copy, QOffscreenSurface* surface,
                              WorkGate& gate, const std::function<void(double)>& progress, const std::string& encoder = {});

}  // namespace e360
