// Works out which of two people says what, from how their voices sound. Plain maths, quick enough to do again after every
// correction. No Qt.
#pragma once

#include "speech/VoicePrint.h"

namespace e360 {

struct Conversation {
    std::vector<Speech> speech;  // as it was given, cut up where the other person takes over
    double alike = 1;            // of the two voices, 1 at most, less when each has a microphone. Above kSameVoice there is probably only one person
};
inline constexpr double kSameVoice = 0.5;

// `marked` is what the person said about who speaks when. It is always kept, and serves as an example for all the rest.
// Without any, person 0 is the one who speaks most.
Conversation tellApart(const std::vector<Speech>& speech, const Heard& heard, const VoiceLooks& looks, const std::vector<Speech>& marked);

}  // namespace e360
