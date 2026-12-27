#include "export/Handoff.h"

#include "media/ClipReader.h"

#include <QXmlStreamWriter>
#include <cmath>
#include <functional>

namespace e360 {
namespace {

QString nameOf(const std::filesystem::path& file) { return QString::fromStdU16String(file.filename().u16string()); }

// The form Premiere writes itself: file://localhost/D%3a/folder/name.mov
QString address(const std::filesystem::path& file) {
    const QString path = QString::fromStdU16String(file.generic_u16string());
    return "file://localhost" + QString(path.startsWith('/') ? "" : "/") + QString::fromLatin1(path.toUtf8().toPercentEncoding("/")).replace("%3A", "%3a");
}

// Things in time order go on as few rows as they fit on. Gives each one's row.
template <class T> std::vector<int> rows(const std::vector<T>& things, const std::function<std::pair<int64_t, int64_t>(const T&)>& span, int& count) {
    std::vector<int64_t> ends;
    std::vector<int> out;
    for (const T& t : things) {
        const auto [from, to] = span(t);
        size_t row = 0;
        // Later ones lie on top, so a row is only used again if nothing after it has something at that time.
        for (size_t i = 0; i < ends.size(); ++i)
            if (ends[i] > from) row = i + 1;
        if (row == ends.size()) ends.push_back(0);
        ends[row] = to;
        out.push_back(int(row));
    }
    count = int(ends.size());
    return out;
}

class Writer {
public:
    explicit Writer(const HandoffTimeline& timeline) : t(timeline), x(&bytes) {}

    QByteArray write() {
        int64_t whole = 0;
        for (const auto& c : t.clips) whole += c.length;
        x.setAutoFormatting(true);
        x.writeStartDocument();
        x.writeDTD("<!DOCTYPE xmeml>");
        x.writeStartElement("xmeml");
        x.writeAttribute("version", "5");
        x.writeStartElement("sequence");
        x.writeAttribute("id", "sequence-1");
        put("name", t.name);
        put("duration", whole);
        rate();
        x.writeStartElement("timecode");
        rate();
        put("string", "00:00:00:00");
        put("frame", 0);
        put("displayformat", "NDF");
        x.writeEndElement();
        x.writeStartElement("media");
        x.writeStartElement("video");
        x.writeStartElement("format");
        picture();
        x.writeEndElement();
        clips(0);
        stills();
        x.writeEndElement();
        x.writeStartElement("audio");
        put("numOutputChannels", 2);
        x.writeStartElement("format");
        x.writeStartElement("samplecharacteristics");
        put("depth", 16);
        put("samplerate", ClipReader::kAudioRate);
        x.writeEndElement();
        x.writeEndElement();
        for (int side : {1, 2}) clips(side);
        sounds();
        x.writeEndDocument();  // closes what is open
        return bytes;
    }

private:
    void put(const char* name, const QString& v) { x.writeTextElement(QLatin1String(name), v); }
    void put(const char* name, int64_t v) { put(name, QString::number(v)); }

    void rate() {
        x.writeStartElement("rate");
        put("timebase", std::llround(t.rate.value()));
        put("ntsc", t.rate.den == 1001 ? "TRUE" : "FALSE");
        x.writeEndElement();
    }

    void picture(bool still = false) {
        x.writeStartElement("samplecharacteristics");
        rate();
        put("width", t.size.width());
        put("height", t.size.height());
        put("anamorphic", "FALSE");
        put("pixelaspectratio", "square");
        put("fielddominance", "none");
        if (still) put("alphatype", "straight");
        x.writeEndElement();
    }

    // Described in full the first time, and by its id after that.
    void file(const QString& id, const std::filesystem::path& path, int64_t frames, bool pictures, bool sound, bool still = false) {
        x.writeStartElement("file");
        x.writeAttribute("id", id);
        if (!described.contains(id)) {
            described << id;
            put("name", nameOf(path));
            put("pathurl", address(path));
            rate();
            put("duration", frames);
            x.writeStartElement("media");
            if (pictures) {
                x.writeStartElement("video");
                picture(still);
                x.writeEndElement();
            }
            if (sound) {
                x.writeStartElement("audio");
                x.writeStartElement("samplecharacteristics");
                put("depth", 16);
                put("samplerate", ClipReader::kAudioRate);
                x.writeEndElement();
                put("channelcount", 2);
                x.writeEndElement();
            }
            x.writeEndElement();
        }
        x.writeEndElement();
    }

    // -1 for a start or an end that lies under a transition, as the format asks.
    void place(const std::filesystem::path& path, int64_t frames, int64_t start, int64_t end, int64_t in, int64_t out) {
        put("name", nameOf(path));
        put("enabled", "TRUE");
        put("duration", frames);
        rate();
        put("start", start);
        put("end", end);
        put("in", in);
        put("out", out);
    }

    void side(int channel) {
        x.writeStartElement("sourcetrack");
        put("mediatype", channel ? "audio" : "video");
        put("trackindex", std::max(1, channel));
        x.writeEndElement();
    }

    void link(const QString& to, bool sound, int track, int index) {
        x.writeStartElement("link");
        put("linkclipref", to);
        put("mediatype", sound ? "audio" : "video");
        put("trackindex", track);
        put("clipindex", index);
        if (sound) put("groupindex", 1);
        x.writeEndElement();
    }

    void change(int64_t start, int64_t end, const char* alignment, bool sound) {
        x.writeStartElement("transitionitem");
        put("start", start);
        put("end", end);
        put("alignment", alignment);
        rate();
        x.writeStartElement("effect");
        put("name", sound ? "Cross Fade (+3dB)" : "Cross Dissolve");
        put("effectid", sound ? "KGAudioTransCrossFade3dB" : "Cross Dissolve");
        if (!sound) put("effectcategory", "Dissolve");
        put("effecttype", "transition");
        put("mediatype", sound ? "audio" : "video");
        put("wipecode", 0);
        put("wipeaccuracy", 100);
        put("startratio", 0);
        put("endratio", 1);
        put("reverse", "FALSE");
        x.writeEndElement();
        x.writeEndElement();
    }

    // The sections: their pictures for channel 0, or one side of their sound.
    void clips(int channel) {
        x.writeStartElement("track");
        int64_t at = 0;
        std::vector<int> heard(t.clips.size());  // counts only clips with sound
        for (size_t i = 0, n = 0; i < t.clips.size(); ++i) heard[i] = t.clips[i].sound ? int(++n) : 0;
        for (size_t i = 0; i < t.clips.size(); ++i) {
            const auto& c = t.clips[i];
            const auto here = [&](size_t j) { return !channel || t.clips[j].sound; };
            // A sound can only fade into another sound.
            const int64_t in = i > 0 && here(i - 1) ? t.clips[i - 1].half : 0, out = i + 1 < t.clips.size() && here(i + 1) ? c.half : 0;
            if (here(i)) {
                x.writeStartElement("clipitem");
                x.writeAttribute("id", QStringLiteral("clip-%1-%2").arg(i + 1).arg(channel));
                place(c.file, c.frames, in ? -1 : at, out ? -1 : at + c.length, c.before - in, c.before + c.length + out);
                file(QStringLiteral("file-%1").arg(i + 1), c.file, c.frames, true, c.sound);
                side(channel);
                if (c.sound)
                    for (int s : {0, 1, 2}) link(QStringLiteral("clip-%1-%2").arg(i + 1).arg(s), s, std::max(1, s), s ? heard[i] : int(i + 1));
                x.writeEndElement();
                if (out) change(at + c.length - out, at + c.length + out, "center", channel);
            }
            at += c.length;
        }
        put("enabled", "TRUE");
        put("locked", "FALSE");
        if (channel) put("outputchannelindex", channel);
        x.writeEndElement();
    }

    void stills() {
        int count = 0;
        const auto row = rows<HandoffTimeline::Still>(t.stills, [](const auto& s) { return std::pair(s.start, s.end); }, count);
        for (int r = 0; r < count; ++r) {
            x.writeStartElement("track");
            for (size_t i = 0; i < t.stills.size(); ++i) {
                if (row[i] != r) continue;
                const auto& s = t.stills[i];
                const int64_t fade = std::min(s.fade, (s.end - s.start) / 2);
                if (fade > 0) change(s.start, s.start + fade, "start-black", false);
                x.writeStartElement("clipitem");
                x.writeAttribute("id", QStringLiteral("title-%1").arg(i + 1));
                place(s.file, s.end - s.start, fade > 0 ? -1 : s.start, fade > 0 ? -1 : s.end, 0, s.end - s.start);
                put("stillframe", "TRUE");
                put("alphatype", "straight");
                file(QStringLiteral("titlefile-%1").arg(i + 1), s.file, s.end - s.start, true, false, true);
                side(0);
                x.writeEndElement();
                if (fade > 0) change(s.end - fade, s.end, "end-black", false);
            }
            put("enabled", "TRUE");
            put("locked", "FALSE");
            x.writeEndElement();
        }
    }

    void levels(const HandoffTimeline::Sound& s) {
        x.writeStartElement("filter");
        x.writeStartElement("effect");
        put("name", "Audio Levels");
        for (const char* what : {"effectid", "effectcategory", "effecttype"}) put(what, "audiolevels");
        put("mediatype", "audio");
        x.writeStartElement("parameter");
        put("parameterid", "level");
        put("name", "Level");
        put("valuemin", 0);
        put("valuemax", "3.98109");
        const auto number = [](double v) { return QString::number(v, 'g', 6); };
        put("value", number(s.volume));
        const auto key = [&](int64_t when, double v) {
            x.writeStartElement("keyframe");
            put("when", when);  // counts from the start of the file
            put("value", number(v));
            x.writeEndElement();
        };
        if (s.fadeIn > 0) key(s.from, 0), key(s.from + s.fadeIn, s.volume);
        if (s.fadeOut > 0) {
            if (s.fadeIn <= 0 || s.fadeIn + s.fadeOut < s.length) key(s.from + s.length - s.fadeOut, s.volume);
            key(s.from + s.length, 0);
        }
        x.writeEndElement();
        x.writeEndElement();
        x.writeEndElement();
    }

    void sounds() {
        int count = 0;
        const auto row = rows<HandoffTimeline::Sound>(t.sounds, [](const auto& s) { return std::pair(s.start, s.start + s.length); }, count);
        for (int r = 0; r < count; ++r)
            for (int channel : {1, 2}) {
                x.writeStartElement("track");
                int index = 0;
                for (size_t i = 0; i < t.sounds.size(); ++i) {
                    if (row[i] != r) continue;
                    const auto& s = t.sounds[i];
                    ++index;
                    x.writeStartElement("clipitem");
                    x.writeAttribute("id", QStringLiteral("music-%1-%2").arg(i + 1).arg(channel));
                    place(s.file, s.frames, s.start, s.start + s.length, s.from, s.from + s.length);
                    file(QStringLiteral("musicfile-%1").arg(i + 1), s.file, s.frames, false, true);
                    side(channel);
                    levels(s);
                    for (int o : {1, 2}) link(QStringLiteral("music-%1-%2").arg(i + 1).arg(o), true, 2 + r * 2 + o, index);
                    x.writeEndElement();
                }
                put("enabled", "TRUE");
                put("locked", "FALSE");
                put("outputchannelindex", channel);
                x.writeEndElement();
            }
    }

    const HandoffTimeline& t;
    QByteArray bytes;
    QXmlStreamWriter x;
    QStringList described;
};

}  // namespace

QByteArray writeTimeline(const HandoffTimeline& timeline) { return Writer(timeline).write(); }

}  // namespace e360
