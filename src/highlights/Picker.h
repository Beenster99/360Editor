// Chooses the best moments from what a clip has to offer. Plain maths, no Qt, quick enough to run again for every change of taste.
#pragma once

#include "highlights/Scout.h"

#include <array>

namespace e360 {

enum class Reason { Bends, Company, Speech, Sound, Scenery };
inline constexpr int kReasonCount = 5;

struct MomentTaste {
    std::array<bool, kReasonCount> on{true, true, true, true, true};
    double together = 60;  // seconds, all moments added up; about, since nobody is cut off in mid-sentence
    double each = 6;
};

struct Moment {
    static constexpr int kNobody = -1;
    int clip = 0;  // which of the clips given
    double start = 0, end = 0;  // seconds of that clip
    Reason why = Reason::Bends;
    double worth = 0;           // 0 to about 1
    int company = kNobody;      // which of the clip's company it is about
};

// How much each reason counts at every kMomentStep, 0 to 1.
std::array<std::vector<double>, kReasonCount> worthOf(const Evidence& clip);
// In the order of the clips, then in time. Never overlapping. Fewer than asked for when there isn't enough worth showing.
std::vector<Moment> pickMoments(const std::vector<const Evidence*>& clips, const MomentTaste& taste);

}  // namespace e360
