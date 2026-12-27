// Makes sound last as long as its pictures when a section plays faster or slower, without changing its pitch.
#pragma once

#include "media/Pace.h"

#include <cstdint>
#include <vector>

namespace e360 {

// Takes sound in the clip's own time, piece by piece, and gives it back in watched time (see Pace). It works with short
// overlapping pieces, each taken from where it fits best onto the one before.
class SoundPacer {
public:
    explicit SoundPacer(const Pace& pace) : m_pace(pace) {}
    // `time` is the time of the first sample, in clip time before and in watched time after. What comes out follows on
    // from the last time. `last` says that no more will come.
    std::vector<int16_t> pace(std::vector<int16_t> samples, double& time, bool last = false);

private:
    const int16_t* at(int64_t sample) const { return m_in.data() + (sample - m_first) * 2; }
    int64_t bestNear(int64_t place) const;
    Pace m_pace;
    std::vector<int16_t> m_in;
    int64_t m_first = 0;     // the clip's sample number of m_in[0]
    double m_begin = 0;      // watched time of the first sample that came out
    int64_t m_made = 0;      // samples that came out so far
    int64_t m_follows = -1;  // what would come next if the last piece simply went on
    bool m_started = false;
};

}  // namespace e360
