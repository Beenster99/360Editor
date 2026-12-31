#include "words/Transcript.h"

#include "speech/Microphones.h"
#include "words/SpeechReader.h"

#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <algorithm>
#include <cmath>

namespace e360 {
namespace {

const QString kSaid = QStringLiteral("words.said");
constexpr double kParagraph = 2;              // seconds of silence
constexpr double kSlow = 0.4, kFast = 2.5;    // speeds at which nobody can follow speech any more

CaptionShape shapeOf(const CaptionStyle& c, double aspect) {
    // How many letters fit, as far as that can be said without the words: a letter is a little over half as wide as it is high.
    const int fit = int(0.9 * std::max(1.0, aspect) * 100 / (c.size * 0.58));
    CaptionShape s;
    s.letters = std::clamp(fit, 8, 42);
    if (c.amount > 0) s.lines = 1;
    if (c.amount == 2) s.words = 3, s.letters = std::min(s.letters, 20);
    return s;
}

}  // namespace

Transcript::Transcript(Player* player, Project* project, QObject* parent) : QObject(parent), m_player(player), m_project(project) {
    connect(project, &Project::changed, this, &Transcript::refresh);
    connect(project, &Project::placeChanged, this, &Transcript::follow);
    connect(&m_files, &ReaderFiles::changed, this, &Transcript::changed);
}

Transcript::~Transcript() {
    m_cancel = true;
    if (m_thread.joinable()) m_thread.join();
}

// ---- From the sections to the text

Transcript::Words Transcript::wordsOf(const Section& s) const {
    const auto found = s.settings.constFind(kSaid);
    if (found == s.settings.constEnd()) return nullptr;
    const QString text = found->toString();
    // The text is shared, not copied, so the same place in memory means the same words.
    for (const auto& [known, words] : m_unpacked)
        if (known.constData() == text.constData() || known == text) return words;
    auto words = std::make_shared<const std::vector<Word>>(unpack(text.toStdString()));
    if (m_unpacked.size() > 64) m_unpacked.erase(m_unpacked.begin());
    m_unpacked.emplace_back(text, words);
    return words;
}

const Section& Transcript::sectionOf(const Said& w) const { return w.section < 0 ? m_project->here() : m_project->state().sections[size_t(w.section)]; }

// The words between the trim marks of a section, in their places on the timeline. -1 is the clip on its own, untrimmed.
std::vector<Transcript::Said> Transcript::collect(int i) const {
    const Section& s = i < 0 ? m_project->here() : m_project->state().sections[size_t(i)];
    std::vector<Said> out;
    const Words words = wordsOf(s);
    if (!words) return out;
    const double end = i < 0 ? 1e9 : m_project->endOfSection(i), first = i < 0 ? 0 : s.trimStart;
    const double start = i < 0 ? 0 : m_project->onTimelineOf(i, first);
    const auto place = [&](double t) { return i < 0 || s.speed.plain() ? start + t - first : m_project->onTimelineOf(i, t); };
    for (size_t k = 0; k < words->size(); ++k) {
        const Word& w = (*words)[k];
        const double middle = (w.start + w.end) / 2;
        if (middle < first || middle >= end) continue;
        out.push_back({i, k, place(std::max(first, w.start)), place(std::min(end, w.end)), 0, 0});
    }
    return out;
}

QStringList Transcript::clipsHere(bool unread) const {
    QStringList out;
    const auto add = [&](const Section& s) {
        if (!s.clip.isEmpty() && !isEmpty(s) && !out.contains(s.clip) && (!unread || !s.settings.contains(kSaid))) out << s.clip;
    };
    if (m_project->previewing() || m_project->state().sections.empty()) add(m_project->here());
    else for (int i = 0; i < m_project->mainCount(); ++i) add(m_project->state().sections[size_t(i)]);
    return out;
}

void Transcript::refresh() {
    std::vector<Said> said;
    QString text;
    const auto& sections = m_project->state().sections;
    const bool alone = m_project->previewing() || sections.empty();
    const auto part = [&](const QString& words) { text += (text.isEmpty() ? "" : "\n\n") + words; };
    for (int i = alone ? -1 : 0; i < (alone ? 0 : m_project->mainCount()); ++i) {
        const Section& s = i < 0 ? m_project->here() : sections[size_t(i)];
        if (isEmpty(s)) continue;
        const Words words = wordsOf(s);
        if (!words) {
            // Several sections of one clip in a row need saying only once.
            if (clips() > unread() && (i <= 0 || sections[size_t(i - 1)].clip != s.clip)) part(tr("[Not listened to yet: %1]").arg(QFileInfo(s.clip).fileName()));
            continue;
        }
        for (Said w : collect(i)) {
            const bool joins = !said.empty() && w.start - said.back().end < kParagraph && sectionOf(said.back()).clip == s.clip;
            if (joins) text += ' ';
            else part({});
            w.from = int(text.size());
            text += QString::fromStdString((*words)[w.index].text);
            w.to = int(text.size());
            said.push_back(w);
        }
    }
    m_said = std::move(said);
    if (text != m_text) {
        m_text = text;
        emit textChanged();
    }
    follow();
    emit changed();
}

void Transcript::follow() {
    const double now = m_project->now() + 1e-3;
    const auto after = std::upper_bound(m_said.begin(), m_said.end(), now, [](double t, const Said& w) { return t < w.start; });
    int current = int(after - m_said.begin()) - 1;
    if (current >= 0 && now > m_said[size_t(current)].end + 0.3) current = -1;
    if (current == m_current) return;
    m_current = current;
    emit currentChanged();
}

QVariantMap Transcript::about(int first, int last) const {
    if (first < 0 || last < first || last >= count()) return {};
    const Said &a = m_said[size_t(first)], &b = m_said[size_t(last)];
    // Words that follow each other in one clip, whatever sections they are in now.
    const bool together = sectionOf(a).clip == sectionOf(b).clip && b.index - a.index == size_t(last - first);
    return {{"first", first}, {"last", last}, {"count", last - first + 1}, {"text", m_text.mid(a.from, b.to - a.from).simplified()},
            {"from", a.from}, {"to", b.to}, {"start", a.start}, {"end", b.end}, {"together", together}};
}

QVariantMap Transcript::words(int from, int to) const {
    if (from > to) std::swap(from, to);
    // The word a click falls in or right behind counts; one that a selection only borders on doesn't.
    const auto touches = [&](const Said& w) { return from == to ? w.from <= from && w.to >= to : w.from < to && w.to > from; };
    const auto first = std::find_if(m_said.begin(), m_said.end(), touches);
    if (first == m_said.end()) return {};
    const auto last = std::find_if_not(first, m_said.end(), touches);
    return about(int(first - m_said.begin()), int(last - m_said.begin()) - 1);
}

// ---- What the person does with it

void Transcript::goTo(int i) {
    if (i >= 0 && i < count()) m_project->goTo(m_said[size_t(i)].start);
}

void Transcript::cut(int first, int last) {
    if (first < 0 || last < first || last >= count() || m_project->previewing()) return;
    std::vector<Word> here;
    for (const Said& w : m_said) here.push_back({w.start, w.end, {}});
    const double from = cutBefore(here, size_t(first)), to = std::min(cutAfter(here, size_t(last)), m_project->timelineLength());
    if (m_project->cutOut(from, to)) m_message.clear();
    else m_message = tr("Something has to stay in the video.");
    emit changed();
}

void Transcript::mark(int first, int last) {
    if (first < 0 || last < first || last >= count() || !m_project->previewing()) return;
    const double from = std::max(0.0, m_said[size_t(first)].start - 0.3), to = std::min(m_player->duration(), m_said[size_t(last)].end + 0.6);
    m_project->clearTrim();
    m_project->setTrimEnd(to);
    m_project->setTrimStart(from);
}

void Transcript::correct(int first, int last, const QString& text) {
    const QVariantMap chosen = about(first, last);
    if (!chosen["together"].toBool()) return;
    const Said a = m_said[size_t(first)], b = m_said[size_t(last)];
    const QString clip = sectionOf(a).clip;
    std::vector<Word> words = *wordsOf(sectionOf(a));
    e360::correct(words, a.index, b.index, text.toStdString());
    keep(clip, words);
}

void Transcript::keep(const QString& clip, const std::vector<Word>& words) {
    const QString packed = QString::fromStdString(pack(words));
    m_project->editSettings({}, [&](const Section& s, QVariantMap& settings) {
        if (s.clip == clip) settings[kSaid] = packed;
    });
}

// ---- Captions

const std::vector<Caption>& Transcript::captions() const {
    if (m_made.version == m_project->settingsVersion()) return m_made.captions;
    m_made.version = m_project->settingsVersion();
    m_made.words.clear();
    for (int i = 0; i < m_project->mainCount(); ++i) {
        const Section& s = m_project->state().sections[size_t(i)];
        const Words clip = wordsOf(s);
        if (!clip) continue;
        const Pace pace(s.trimStart, m_project->endOfSection(i), s.speed);
        for (const Said& w : collect(i)) {
            const Word& own = (*clip)[w.index];
            const double speed = s.speed.plain() ? 1 : pace.speedAt(own.start);
            if (speed >= kSlow && speed <= kFast) m_made.words.push_back({w.start, w.end, own.text});
        }
    }
    m_made.captions = captionsFor(m_project->aspect());
    return m_made.captions;
}

std::vector<Caption> Transcript::captionsFor(double aspect) const {
    return captionsOf(m_made.words, shapeOf(m_project->state().captions, aspect), m_project->timelineLength());
}

std::vector<Title> Transcript::captionTitles(double aspect) const {
    const CaptionStyle& c = m_project->state().captions;
    std::vector<Title> out;
    if (!c.show) return out;
    Title t;
    t.fade = 0;
    t.font = c.font;
    t.size = c.size;
    t.bold = c.bold;
    t.color = c.color;
    t.back = c.back;
    // Their last lines stay at one height, however many there are.
    double high[2];
    for (int lines : {1, 2}) {
        t.text = lines == 1 ? "Ag" : "Ag\nAg";
        high[lines - 1] = titleBox(t, aspect).height();
    }
    const auto& own = captions();  // also collects the words
    for (const Caption& k : aspect == m_project->aspect() ? own : captionsFor(aspect)) {
        t.start = k.start;
        t.seconds = k.end - k.start;
        t.text = QString::fromStdString(k.text);
        const double h = high[k.lines - 1];
        t.y = std::clamp(1 - c.rise / 100 - h / 2, h / 2, 1 - h / 2);
        out.push_back(t);
    }
    return out;
}

QByteArray Transcript::subtitles() const { return QByteArray::fromStdString(subtitleFile(captions())); }

bool Transcript::saveSubtitles(const QUrl& url) {
    QString file = url.toLocalFile();
    if (QFileInfo(file).suffix().compare("srt", Qt::CaseInsensitive) != 0) file += ".srt";
    QSaveFile out(file);
    const QByteArray bytes = subtitles();
    const bool ok = out.open(QIODevice::WriteOnly) && out.write(bytes) == bytes.size() && out.commit();
    m_message = ok ? tr("Saved as %1.").arg(QFileInfo(file).fileName()) : tr("The subtitles could not be saved: %1").arg(out.errorString());
    emit changed();
    return ok;
}

QUrl Transcript::suggestedFile() const {
    const QFileInfo project(m_project->suggestedFile().toLocalFile());
    return QUrl::fromLocalFile(project.absolutePath() + '/' + project.completeBaseName() + ".srt");
}

// ---- Listening

void Transcript::listen() { start(clipsHere(true)); }
void Transcript::listenAgain() { start(clipsHere(false)); }

void Transcript::start(const QStringList& clips) {
    if (m_running || clips.isEmpty() || !m_files.ready()) return;
    if (m_thread.joinable()) m_thread.join();
    m_running = true;
    m_cancel = false;
    m_progress = 0;
    m_message.clear();
    emit changed();
    emit progressChanged();
    m_thread = std::thread([this, clips, folder = m_files.folder()] {
        QFile file(":/speech/silero_vad_16k.onnx");
        const QByteArray finder = file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
        for (qsizetype i = 0; i < clips.size() && !m_cancel; ++i) {
            std::string error;
            auto words = readSpeech(std::filesystem::path(clips[i].toStdU16String()), folder, {finder.constData(), size_t(finder.size())}, m_cancel,
                                    [&, this](double done) {
                                        QMetaObject::invokeMethod(this, [this, all = (double(i) + done) / double(clips.size())] {
                                            m_progress = all;
                                            emit progressChanged();
                                        }, Qt::QueuedConnection);
                                    }, error);
            if (error == kNoSound && clips.size() > 1) words.emplace(), error.clear();  // nothing to hear, but no reason to complain
            if (words || !error.empty())
                QMetaObject::invokeMethod(this, [this, clip = clips[i], words = std::move(words), error = QString::fromStdString(error)] { onRead(clip, words, error); }, Qt::QueuedConnection);
        }
        QMetaObject::invokeMethod(this, [this] { onDone(); }, Qt::QueuedConnection);
    });
}

void Transcript::stop() {
    if (m_running) m_cancel = true;
}

void Transcript::onRead(const QString& clip, const std::optional<std::vector<Word>>& words, const QString& error) {
    if (words) keep(clip, *words);
    if (!error.isEmpty()) m_message = QFileInfo(clip).fileName() + ": " + error;
}

void Transcript::onDone() {
    m_thread.join();
    m_running = false;
    emit changed();
}

}  // namespace e360
