#include "assistant/Briefing.h"

#include "assistant/EditPlan.h"
#include "media/PhotoFile.h"
#include "words/Words.h"

#include <QFileInfo>
#include <QSet>
#include <algorithm>
#include <cmath>

namespace e360 {
namespace {

QString num(double v) { return QString::number(std::round(v * 100) / 100, 'g', 8); }
QString nameOf(const Section& s) { return '"' + QFileInfo(s.clip).fileName().simplified() + '"'; }
int clipOf(const Project& project, const Section& s) {
    const auto& media = project.state().media;
    return int(std::find_if(media.begin(), media.end(), [&](const Section& m) { return m.clip == s.clip; }) - media.begin()) + 1;
}
bool photo(const Section& s) { return isPhotoFile(std::filesystem::path(s.clip.toStdU16String())); }

QString inWords(const CameraPose& p) {
    const QString look = p.wide < 0.3 ? "flat" : p.wide < 0.9 ? "wide" : p.wide < 1.5 ? "planet" : "ball";
    return QString("pan %1 tilt %2 look %3 fov %4").arg(num(std::round(p.yaw)), num(std::round(p.pitch)), look, num(std::round(p.fov)));
}

QString viewOf(const Section& s, double end) {
    if (s.follow) return "follows a tracked subject";
    if (s.track.keys.empty()) return "view stays at " + inWords(s.track.still);
    QStringList keys;
    for (const Keyframe& k : s.track.keys)
        if (k.time >= s.trimStart - 1 && k.time <= end + 1) keys << QString("at %1 %2").arg(num(k.time), inWords(k.pose));
    if (keys.size() > 12) return QString("%1 keyframes, the first %2, the last %3").arg(keys.size()).arg(keys.first(), keys.last());
    return keys.isEmpty() ? "view stays at " + inWords(s.track.at(s.trimStart)) : "keyframes: " + keys.join("; ");
}

struct Phrase { double start, end; QString text; };
std::vector<Phrase> phrases(const std::vector<Word>& words) {
    std::vector<Phrase> out;
    for (const Word& w : words) {
        const QString text = QString::fromStdString(w.text);
        const bool on = !out.empty() && w.start - out.back().end < 0.8 && w.end - out.back().start < 12 && !out.back().text.endsWith('.') && !out.back().text.endsWith('?') && !out.back().text.endsWith('!');
        if (on) out.back().text += ' ' + text, out.back().end = w.end;
        else out.push_back({w.start, w.end, text});
    }
    return out;
}
std::vector<Word> wordsOf(const Section& s) { return unpack(s.settings.value("words.said").toString().toStdString()); }

}  // namespace

QStringList clipsOf(const Project& project) {
    QStringList out;
    for (const Section& m : project.state().media) out << m.clip;
    return out;
}

bool hasAny(const Project& project, const QStringList& clips) {
    const auto& media = project.state().media;
    return std::any_of(media.begin(), media.end(), [&](const Section& m) { return clips.contains(m.clip); });
}

QString describeProject(const Project& project) {
    static const char* const changes[] = {"none", "dissolve", "black", "white", "wipe"};
    const ProjectState& state = project.state();
    QStringList out;
    out << QString("The video has the shape %1 and is %2 s long. Captions are %3. Fade out at the end: %4 s.")
               .arg(state.output.shape, num(project.timelineLength()), state.captions.show ? "on" : "off", num(state.fadeOut));
    out << "" << (state.sections.empty() ? "The timeline is empty." : "Timeline:");
    for (int i = 0; i < project.mainCount(); ++i) {
        const Section& s = state.sections[size_t(i)];
        const double end = project.endOfSection(i);
        if (isEmpty(s)) {
            out << QString("Section %1: empty space, black and silent for %2 s").arg(i + 1).arg(num(end - s.trimStart));
            continue;
        }
        QStringList about{QString("Section %1: clip %2, %3 to %4 of the clip").arg(i + 1).arg(clipOf(project, s)).arg(num(s.trimStart), num(end))};
        if (!s.speed.plain()) about << (s.speed.start == s.speed.end ? "speed " + num(s.speed.start) : QString("speed %1 to %2").arg(num(s.speed.start), num(s.speed.end)));
        if (s.entrance != Blend::None) about << QString("transition %1 of %2 s").arg(changes[int(s.entrance)], num(s.entranceSeconds));
        if (Project::soundLink(s)) about << "its sound lies apart";
        else if (const double v = project.volumeOf(s); v != 1) about << "volume " + num(v);
        if (const auto adjusted = adjustmentsOf(s); !adjusted.isEmpty()) about << "adjusted: " + adjusted.join(", ");
        if (project.facts(s.clip).is360) about << viewOf(s, end);
        out << about.join(", ");
    }
    for (int i = project.mainCount(); i < int(state.sections.size()); ++i)
        out << QString("Over that, from %1 to %2 s of the video: clip %3. It stays there whatever the edit is").arg(num(project.startOfSection(i)), num(project.startOfSection(i) + project.lengthOfSection(i))).arg(clipOf(project, state.sections[size_t(i)]));
    for (const Title& t : state.titles) out << QString("Title from %1 to %2 s of the video: \"%3\"").arg(num(t.start), num(t.end()), t.text.simplified());
    for (const Music& m : state.music) out << QString(m.link ? "Sound of a clip from %1 s of the video: \"%2\"" : "Music from %1 s of the video: \"%2\"").arg(num(m.start), QFileInfo(m.file).fileName().simplified());
    out << "" << "Clips:";
    for (int i = 0; i < int(state.media.size()); ++i) {
        const Section& m = state.media[size_t(i)];
        const ClipFacts& f = project.facts(m.clip);
        if (!f.usable()) out << QString("Clip %1: %2, can't be used").arg(i + 1).arg(nameOf(m));
        else out << QString("Clip %1: %2, %3, %4").arg(i + 1).arg(nameOf(m), f.is360 ? "360" : "ordinary", photo(m) ? QString("a photo that can show for up to %1 s").arg(num(f.duration)) : num(f.duration) + " s long");
    }
    return out.join('\n');
}

QString describeSpeech(const Project& project, bool timeline) {
    QStringList out;
    const ProjectState& state = project.state();
    if (timeline) {
        for (int i = 0; i < project.mainCount(); ++i) {
            const Section& s = state.sections[size_t(i)];
            const double end = project.endOfSection(i);
            auto words = wordsOf(s);
            std::erase_if(words, [&](const Word& w) { return (w.start + w.end) / 2 < s.trimStart || (w.start + w.end) / 2 >= end; });
            for (const Phrase& p : phrases(words)) out << QString("%1 to %2: %3").arg(num(project.onTimelineOf(i, p.start)), num(project.onTimelineOf(i, p.end)), p.text);
        }
        return out.join('\n');
    }
    for (int i = 0; i < int(state.media.size()); ++i)
        for (const Phrase& p : phrases(wordsOf(state.media[size_t(i)]))) out << QString("Clip %1, %2 to %3: %4").arg(i + 1).arg(num(p.start), num(p.end), p.text);
    return out.join('\n');
}

int glancesFor(const Project& project) {
    double seconds = 0;
    for (const Section& m : project.state().media) seconds += photo(m) ? 8 : project.facts(m.clip).duration;
    return std::clamp(int(std::lround(seconds / 8)), 6, 40);
}

std::vector<Glance> spreadGlances(const Project& project, int most) {
    std::vector<Glance> out;
    const ProjectState& state = project.state();
    std::vector<int> usable;
    double whole = 0;
    const auto lengthOf = [&](int i) { return photo(state.media[size_t(i)]) ? 8 : project.facts(state.media[size_t(i)].clip).duration; };
    for (int i = 0; i < int(state.media.size()); ++i)
        if (project.facts(state.media[size_t(i)].clip).usable()) usable.push_back(i), whole += lengthOf(i);
    if (usable.empty() || most < 1) return out;
    // With more clips than pictures, some clips go without.
    const double skip = std::max(1.0, double(usable.size()) / most);
    for (double k = 0; size_t(k) < usable.size(); k += skip) {
        const int i = usable[size_t(k)];
        const double length = lengthOf(i);
        const int count = photo(state.media[size_t(i)]) ? 1 : std::max(1, int((most - int(usable.size() / skip)) * length / whole) + 1);
        for (int n = 0; n < count; ++n) out.push_back({i, length * (n + 0.5) / count});
    }
    for (int i = 0; i < int(state.sections.size()) && int(out.size()) < most * 3 / 2; ++i) {
        const Section& s = state.sections[size_t(i)];
        const int clip = clipOf(project, s) - 1;
        const double end = project.endOfSection(i);
        if (!project.facts(s.clip).usable() || photo(s) || isEmpty(s) || clip >= int(state.media.size())) continue;
        if (std::none_of(out.begin(), out.end(), [&](const Glance& g) { return g.media == clip && g.time >= s.trimStart && g.time < end; })) out.push_back({clip, (s.trimStart + end) / 2});
    }
    std::sort(out.begin(), out.end(), [](const Glance& a, const Glance& b) { return a.media != b.media ? a.media < b.media : a.time < b.time; });
    return out;
}

QString captionOf(const Glance& g, const Project& project) {
    const Section& m = project.state().media[size_t(g.media)];
    return QString("Clip %1%2%3").arg(g.media + 1).arg(photo(m) ? QString() : " at " + num(g.time) + " s", project.facts(m.clip).is360 ? ", whole scene" : "");
}

}  // namespace e360
