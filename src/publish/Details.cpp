#include "publish/Details.h"

#include <QCoreApplication>
#include <QRegularExpression>
#include <algorithm>
#include <cmath>

namespace e360 {
namespace {

QString tr(const char* text) { return QCoreApplication::translate("Publish", text); }

const QString kChaptersHere = QStringLiteral("{chapters}");

QString clock(int seconds, bool hours) {
    const QString rest = QStringLiteral("%1:%2").arg(seconds / 60 % 60, 2, 10, QChar('0')).arg(seconds % 60, 2, 10, QChar('0'));
    return hours ? QStringLiteral("%1:%2").arg(seconds / 3600).arg(rest) : rest;
}

// YouTube knows whole seconds only.
int second(double t) { return int(std::floor(t + 1e-6)); }

}  // namespace

int letters(const QString& text) { return int(text.toUcs4().size()); }

QStringList tagList(const QString& tags) {
    QStringList out;
    for (QString t : tags.split(QRegularExpression("[,\\n]"))) {
        t = t.simplified();
        while (t.startsWith('#')) t = t.mid(1).trimmed();
        if (!t.isEmpty() && !out.contains(t, Qt::CaseInsensitive)) out << t;
    }
    return out;
}

int tagLetters(const QStringList& tags) {
    int sum = std::max(0, int(tags.size()) - 1);
    for (const QString& t : tags) sum += letters(t) + (t.contains(' ') ? 2 : 0);
    return sum;
}

QString chapterList(const std::vector<Chapter>& chapters, double seconds) {
    QStringList out;
    for (const Chapter& c : chapters) out << (clock(second(c.start), seconds >= 3600) + ' ' + c.name).trimmed();
    return out.join('\n');
}

QString fullDescription(const Publish& details, const std::vector<Chapter>& chapters, double seconds) {
    const QString list = chapterList(chapters, seconds);
    QString text = details.description;
    if (text.contains(kChaptersHere)) text.replace(kChaptersHere, list);
    else if (!list.isEmpty()) text = text.trimmed().isEmpty() ? list : text.trimmed() + "\n\n" + list;
    return text.trimmed();
}

std::vector<Problem> problemsOf(const Publish& d, const std::vector<Chapter>& chapters, const Around& around) {
    std::vector<Problem> out;
    const auto stop = [&](const QString& text, const char* fix) { out.push_back({text, true, fix, -1}); };
    const auto advise = [&](const QString& text, const char* fix = "", int at = -1) { out.push_back({text, false, fix, at}); };
    const auto angled = [](const QString& s) { return s.contains('<') || s.contains('>'); };

    if (d.title.trimmed().isEmpty()) stop(tr("Your video needs a title."), "title");
    else if (letters(d.title.trimmed()) > kMostTitleLetters) stop(tr("The title is too long. YouTube takes %1 letters.").arg(kMostTitleLetters), "title");
    if (angled(d.title)) stop(tr("YouTube doesn't allow < or > in a title."), "title");
    const QString description = fullDescription(d, chapters, around.seconds);
    if (letters(description) > kMostDescriptionLetters) stop(tr("The description is too long. YouTube takes %1 letters, chapters included.").arg(kMostDescriptionLetters), "description");
    if (angled(description)) stop(tr("YouTube doesn't allow < or > in a description or in the names of chapters."), "description");
    const QStringList tags = tagList(d.tags);
    if (tagLetters(tags) > kMostTagLetters) stop(tr("There are too many tags. YouTube takes %1 letters of them.").arg(kMostTagLetters), "tags");
    if (angled(d.tags)) stop(tr("YouTube doesn't allow < or > in tags."), "tags");
    if (around.seconds > 12 * 3600) stop(tr("YouTube takes videos of up to 12 hours."), "");

    if (std::any_of(tags.begin(), tags.end(), [](const QString& t) { return letters(t) > kLongestTag; }))
        advise(tr("A tag is longer than %1 letters, so YouTube would leave it out. Put commas between tags.").arg(kLongestTag), "tags");
    if (!around.thumbnail) advise(tr("There is no thumbnail yet. YouTube will pick a picture by itself."), "thumbnail");
    if (!chapters.empty()) {
        if (int(chapters.size()) < kFewestChapters) advise(tr("YouTube shows chapters only when there are at least three."));
        if (second(chapters.front().start) > 0) advise(tr("YouTube shows chapters only when the first is at the very start."), "chapter", 0);
        for (size_t i = 0; i < chapters.size(); ++i) {
            const int start = second(chapters[i].start), end = second(i + 1 < chapters.size() ? chapters[i + 1].start : around.seconds);
            const QString at = clock(start, around.seconds >= 3600);
            if (chapters[i].name.trimmed().isEmpty()) advise(tr("The chapter at %1 has no name.").arg(at), "chapter", int(i));
            // Without this one, the chapter before it lasts longer. The first has none before it, so the next one goes.
            if (end - start < kShortestChapter) advise(tr("The chapter at %1 is shorter than %2 seconds, so YouTube would show no chapters.").arg(at).arg(kShortestChapter), chapters.size() > 1 ? "join" : "", i ? int(i) : 1);
        }
    }
    if (!around.captions && around.unheard) advise(tr("There are no captions. Many people watch without sound."), "transcript");
    if (!around.wide) advise(tr("Your project has another shape. The video for YouTube is wide, so check the framing in 16:9."));
    if (around.seconds > 15 * 60) advise(tr("Videos longer than 15 minutes need a verified YouTube account."));
    return out;
}

QString fileNameOf(const QString& title) {
    QString name = title;
    name.replace(QRegularExpression("[\\\\/:*?\"<>|\\x00-\\x1f]"), " ");
    name = name.simplified().left(80);
    // Windows drops dots and spaces at the end, and half a letter is no letter.
    while (!name.isEmpty() && (name.back() == '.' || name.back() == ' ' || name.back().isHighSurrogate())) name.chop(1);
    static const QRegularExpression taken("^(con|prn|aux|nul|com\\d|lpt\\d)(\\..*)?$", QRegularExpression::CaseInsensitiveOption);
    if (taken.match(name).hasMatch()) name.prepend('_');
    return name.isEmpty() ? tr("Video") : name;
}

}  // namespace e360
