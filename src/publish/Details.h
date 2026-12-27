// YouTube's rules for what is written beside a video. Nothing here needs a window, a project or the internet.
#pragma once

#include "project/Publish.h"

#include <QStringList>
#include <vector>

namespace e360 {

// https://developers.google.com/youtube/v3/docs/videos and https://support.google.com/youtube/answer/9884579, read on
// 27 December 2026.
inline constexpr int kMostTitleLetters = 100;
inline constexpr int kMostDescriptionLetters = 5000;
inline constexpr int kMostTagLetters = 500;   // of all of them
inline constexpr int kLongestTag = 100;       // a longer one is dropped without a word
inline constexpr int kFewestChapters = 3;
inline constexpr int kShortestChapter = 10;  // seconds

int letters(const QString& text);
QStringList tagList(const QString& tags);  // each once, without spaces round it or a # before it
int tagLetters(const QStringList& tags);   // as YouTube counts them: with something between them, and quotes round those with spaces

// "00:00 Start" and so on, a line for each. Hours only when the video has them.
QString chapterList(const std::vector<Chapter>& chapters, double seconds);
// The description as it goes up: with the chapters where it says {chapters}, or below it.
QString fullDescription(const Publish& details, const std::vector<Chapter>& chapters, double seconds);

// What is known about the rest of the video.
struct Around {
    double seconds = 0;
    bool wide = true;       // the project's own shape is 16:9
    bool thumbnail = false;
    bool captions = false;
    bool unheard = false;   // there is a clip that nobody has written down the words of
};

struct Problem {
    QString text;
    bool stops = false;  // YouTube would refuse it
    // What a button beside it can do: "title", "description", "tags", "thumbnail", "transcript", "chapter" (go to number
    // `at`), "join" (take away number `at`), or nothing.
    QString fix;
    int at = -1;
    bool operator==(const Problem&) const = default;
};
// What YouTube would refuse, then what would look wrong.
std::vector<Problem> problemsOf(const Publish& details, const std::vector<Chapter>& chapters, const Around& around);

// A title as the name of a file or folder, on any system. Never empty.
QString fileNameOf(const QString& title);

}  // namespace e360
