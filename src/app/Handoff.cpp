// What another editor needs to carry on with a project: a finished video of each section with some spare frames, the
// titles as pictures, the captions as subtitles, the music as sound files, and a timeline that puts them together.
#include "app/Session.h"
#include "export/Handoff.h"

#include <QFile>
#include <QFileInfo>
#include <QPainter>
#include <algorithm>
#include <cmath>
#include <fstream>

namespace e360 {
namespace {

constexpr double kSpare = 1;  // seconds before and after each section, where the clip has them

std::filesystem::path toPath(const QString& s) { return std::filesystem::path(s.toStdU16String()); }

bool writeSound(const std::filesystem::path& file, const SoundFile& sound) {
    std::ofstream out(file, std::ios::binary);
    const auto put = [&](uint32_t v, int bytes) { for (int i = 0; i < bytes; ++i) out.put(char(v >> (8 * i))); };
    const auto size = uint32_t(sound.samples.size() * 2);
    out << "RIFF";
    put(36 + size, 4);
    out << "WAVEfmt ";
    put(16, 4), put(1, 2), put(2, 2), put(SoundFile::kRate, 4), put(SoundFile::kRate * 4, 4), put(4, 2), put(16, 2);
    out << "data";
    put(size, 4);
    out.write(reinterpret_cast<const char*>(sound.samples.data()), std::streamsize(size));  // little-endian, as every PC we run on
    out.close();
    return !out.fail();
}

// The part of a file's name that says what it is.
QString plain(const QString& path) {
    QString name = QFileInfo(path).completeBaseName();
    for (QChar& c : name)
        if (QStringLiteral("<>:\"/\\|?*").contains(c)) c = '_';
    return name;
}

}  // namespace

ExportTask Session::handoff(const ExportSettings& base, const QString& folder) {
    player.pause();
    ExportTask task;
    task.folder = toPath(folder);
    HandoffTimeline plan;
    plan.name = QFileInfo(folder).fileName();
    plan.rate = exactRate(base.fps);
    plan.size = {base.width, base.height};
    const double fps = plan.rate.value();
    const QString suffix = QString::fromLatin1(fileSuffix(base.codec));
    std::vector<int64_t> wanted;  // half of each dissolve, as far as the edit goes
    double planned = 0;
    int64_t cut = 0;
    const auto framesUntil = [&](double t) { return int64_t(std::ceil(t * fps - 0.01)); };
    int number = 0;
    for (const SectionJob& job : project.jobs()) {
        const Section& s = job.section;
        const double lasts = (s.trimEnd - s.trimStart) * 2 / (s.speed.start + s.speed.end);
        const double start = planned;
        planned += std::max(0.0, lasts);
        const int64_t next = framesUntil(planned);
        if (next <= cut) continue;
        HandoffTimeline::Clip clip;
        clip.length = next - cut;
        cut = next;
        ExportSettings one = base;
        ExportPart p = part(job, project.shape());
        // Fades through black or white are part of the video. The other editor makes the dissolves, from the spare frames.
        const auto spare = [&](const Joint& j, double have) {
            if ((!j.both() && j.half > 0) || s.speed.start != s.speed.end) return int64_t(0);
            return std::max<int64_t>(0, int64_t(std::min(std::max(kSpare, j.half), have / s.speed.start) * fps));
        };
        clip.before = spare(p.in, s.trimStart);
        const int64_t after = spare(p.out, project.facts(s.clip).duration - s.trimEnd);
        wanted.push_back(p.out.both() ? int64_t(std::llround(p.out.half * fps)) : 0);
        p.start -= double(clip.before) / fps * s.speed.start;
        p.end += double(after) / fps * s.speed.end;
        if (p.in.both()) p.in = {};
        if (p.out.both()) p.out = {};
        clip.sound = base.sound && project.facts(s.clip).hasAudio && !Project::soundLink(s);
        clip.file = task.folder / toPath(QStringLiteral("%1 %2%3").arg(++number, 2, 10, QChar('0')).arg(isEmpty(s) ? QStringLiteral("empty") : plain(s.clip), suffix));
        one.output = clip.file;
        one.sound = clip.sound;
        // Moving gauges can't be stills on a track of their own, so they are part of the video.
        if (!project.state().gps.files.empty())
            one.overlays = [gauges = gps.set()->copy(), from = start - double(clip.before) / fps](double seconds, QSize picture) { return gauges->at(from + seconds, picture); };
        one.parts = {std::move(p)};
        task.steps.push_back(std::move(one));
        plan.clips.push_back(std::move(clip));
    }

    struct Words {
        Title title;
        std::filesystem::path file;
    };
    std::vector<Words> words;
    for (const Title& t : project.titlesShown()) {
        // One that is covered for part of its time stays whole: the other editor has it on a track above.
        if (std::any_of(t.covered.begin(), t.covered.end(), [&](const auto& c) { return c.first <= t.start && c.second >= t.end(); })) continue;
        const int64_t start = std::llround(t.start * fps), end = std::min<int64_t>(cut, std::llround(t.end() * fps));
        if (t.text.trimmed().isEmpty() || end <= start) continue;
        words.push_back({t, task.folder / toPath(QStringLiteral("title %1.png").arg(words.size() + 1, 2, 10, QChar('0')))});
        plan.stills.push_back({words.back().file, start, end, std::llround(t.fade * fps)});
    }
    std::vector<MusicPiece> music;
    if (base.sound) music = project.musicPieces();
    for (MusicPiece& m : music) {
        // A clip's sound can reach out before the video, or before what was read of it.
        const int64_t skip = std::max({int64_t(0), -m.at, -m.from});
        m.at += skip, m.from += skip, m.length = std::max<int64_t>(0, m.length - skip), m.fadeIn = std::max<int64_t>(0, m.fadeIn - skip);
    }
    for (size_t i = 0; i < music.size(); ++i) {
        const MusicPiece& m = music[i];
        const auto frames = [&](int64_t samples) { return int64_t(std::llround(double(samples) / SoundFile::kRate * fps)); };
        const auto file = task.folder / toPath(QStringLiteral("%1 %2 %3.wav").arg(m.clip ? "sound" : "music").arg(i + 1, 2, 10, QChar('0')).arg(plain(m.file)));
        const int64_t whole = int64_t(double(m.sound->length()) / SoundFile::kRate * fps), from = std::min(frames(m.from), whole);
        plan.sounds.push_back({file, whole, frames(m.at), from, std::min(frames(m.length), whole - from), frames(m.fadeIn), frames(m.fadeOut), m.volume});
    }

    const QByteArray subtitles = project.state().captions.show && transcript.captionCount() > 0 ? transcript.subtitles() : QByteArray();
    task.finish = [subtitles, plan = std::move(plan), wanted = std::move(wanted), words = std::move(words), music = std::move(music), folder = task.folder](const std::vector<ExportResult>& made) mutable {
        ExportResult r;
        bool shorter = false;
        for (size_t i = 0; i < plan.clips.size(); ++i) {
            auto& c = plan.clips[i];
            c.file = made[i].output;
            c.frames = made[i].frames;
            // A clip can turn out to have fewer pictures than it says. Then the edit gets shorter, as in a finished video.
            c.before = std::clamp<int64_t>(c.before, 0, std::max<int64_t>(0, c.frames - 1));
            c.length = std::clamp<int64_t>(c.length, 1, std::max<int64_t>(1, c.frames - c.before));
        }
        for (size_t i = 0; i + 1 < plan.clips.size(); ++i) {
            auto &c = plan.clips[i], &n = plan.clips[i + 1];
            const int64_t room = std::min({c.frames - c.before - c.length, n.before, c.length / 2, n.length / 2});
            c.half = std::clamp<int64_t>(room, 0, wanted[i]);
            shorter = shorter || c.half < wanted[i] - 1;
        }
        const auto fail = [&](const std::filesystem::path& file) {
            r.error = tr("\"%1\" could not be written. Is the disk full?").arg(QString::fromStdU16String(file.filename().u16string())).toStdString();
            return r;
        };
        for (const Words& w : words) {
            QImage page(plan.size, QImage::Format_ARGB32_Premultiplied);
            page.fill(Qt::transparent);
            const Overlay o = drawTitle(w.title, plan.size);
            if (o.image) QPainter(&page).drawImage(QPointF(std::round(o.place.x() * page.width()), std::round(o.place.y() * page.height())), *o.image);
            if (!page.save(QString::fromStdU16String(w.file.u16string()))) return fail(w.file);
        }
        for (size_t i = 0; i < music.size(); ++i)
            if (!writeSound(plan.sounds[i].file, *music[i].sound)) return fail(plan.sounds[i].file);
        if (!subtitles.isEmpty()) {
            const auto file = folder / "captions.srt";
            QFile srt(QString::fromStdU16String(file.u16string()));
            if (!srt.open(QIODevice::WriteOnly) || srt.write(subtitles) != subtitles.size() || !srt.flush()) return fail(file);
        }
        r.output = folder / toPath(plan.name + " timeline.xml");
        QFile xml(QString::fromStdU16String(r.output.u16string()));
        const QByteArray text = writeTimeline(plan);
        if (!xml.open(QIODevice::WriteOnly) || xml.write(text) != text.size() || !xml.flush()) return fail(r.output);
        if (shorter) r.warning = tr("Some dissolves are shorter or left out, because the clips have too little beyond their cuts, or change speed there.").toStdString();
        r.ok = true;
        return r;
    };
    return task;
}

}  // namespace e360
