// Words with their times, and the captions made from them. Plain maths, no Qt and no models.
#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace e360 {

// Something that was said, with the punctuation behind it. Seconds of the clip, or of the timeline.
struct Word {
    double start = 0, end = 0;
    std::string text;  // UTF-8, never empty and without spaces
    bool operator==(const Word&) const = default;
};

// As they are kept in a section's settings: a line for each word.
std::string pack(const std::vector<Word>& words);
std::vector<Word> unpack(std::string_view text);

// The words of `text` in place of those from `first` to `last`. As many words as before keep the old times; otherwise
// they share the time by their length. An empty text takes the words away.
void correct(std::vector<Word>& words, size_t first, size_t last, std::string_view text);

// Where to cut before word `i`, or after the last one when `i` is their number, so that no word loses its beginning. A pause
// longer than a breath stays with the words before it, because there may be something to see.
double cutBefore(const std::vector<Word>& words, size_t i);
double cutAfter(const std::vector<Word>& words, size_t i);

struct Caption {
    double start = 0, end = 0;
    std::string text;  // with a line break where it goes on two lines
    int lines = 1;
    bool operator==(const Caption&) const = default;
};
struct CaptionShape {
    int letters = 42;  // most in a line
    int lines = 2;
    int words = 1000;  // most at once
};
// Divides what is said into captions that read well: they break at pauses and the ends of sentences where they can, and
// stay long enough to read. `words` are in order, in timeline time.
std::vector<Caption> captionsOf(const std::vector<Word>& words, const CaptionShape& shape, double end);
std::string subtitleFile(const std::vector<Caption>& captions);  // .srt

}  // namespace e360
