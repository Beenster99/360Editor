// The tracks of the timeline: rows for video, photos, text and sound. A picture or title on a higher track covers what is below it.
#pragma once

#include <QString>
#include <algorithm>
#include <vector>

namespace e360 {

enum class TrackKind { Video, Photo, Text, Audio };
constexpr int kTrackKindCount = 4;

struct Track {
    int id = 0;
    TrackKind kind = TrackKind::Video;
    int number = 1;       // in its name: Video 1
    bool hidden = false;  // neither seen nor heard
    bool locked = false;  // nothing on it can be changed
    bool operator==(const Track&) const = default;
};

// The one that every project has. Its clips lie end to end and make room for each other; on the others each stays where it was put.
constexpr int kMainTrack = 1;
constexpr int kTextTrack = 2, kPhotoTrack = 3, kAudioTrack = 4;  // the first of the others, in a new project

inline bool holdsClips(TrackKind k) { return k == TrackKind::Video || k == TrackKind::Photo; }

// From the top down. Tracks for sound come last, because their order means nothing.
inline std::vector<Track> usualTracks() {
    return {{kTextTrack, TrackKind::Text}, {kPhotoTrack, TrackKind::Photo}, {kMainTrack, TrackKind::Video}, {kAudioTrack, TrackKind::Audio}};
}
inline const Track* trackOf(const std::vector<Track>& tracks, int id) {
    const auto it = std::find_if(tracks.begin(), tracks.end(), [&](const Track& t) { return t.id == id; });
    return it == tracks.end() ? nullptr : &*it;
}
inline bool isLocked(const std::vector<Track>& tracks, int id) {
    const Track* t = trackOf(tracks, id);
    return t && t->locked;
}
// Adds one where it belongs: over the others of its kind, or under them for sound. Returns its id.
int addTrack(std::vector<Track>& tracks, TrackKind kind);

}  // namespace e360
