// Words and captions on their own, cutting the timeline by them, fetching the speech reader, and reading with the real one
// when E360_WORDS_DIR says where it is.
#include "media/SoundFile.h"
#include "speech/Microphones.h"
#include "words/SpeechReader.h"
#include "words/Transcript.h"
#include "Wav.h"

#include <QCryptographicHash>
#include <QFile>
#include <QGuiApplication>
#include <QQuickWindow>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>
#include <cmath>
#include <cstdio>
#include <random>

using namespace e360;

static int failures = 0;
static void check(bool ok, const QString& what) {
    if (ok) return;
    ++failures;
    std::printf("FAIL %s\n", qPrintable(what));
}
static bool near(double a, double b, double by = 0.011) { return std::abs(a - b) <= by; }

// `text` said at a steady pace: a third of a second a word, 0.3 of it sound.
static std::vector<Word> say(const std::string& text, double from) {
    std::vector<Word> out;
    for (size_t i = 0; i < text.size();) {
        const size_t end = std::min(text.find(' ', i), text.size());
        out.push_back({from, from + 0.3, text.substr(i, end - i)});
        from += 1.0 / 3;
        i = end + 1;
    }
    return out;
}

static void plain() {
    auto words = say("We ride to the caf\u00e9 today.", 5);
    const auto again = unpack(pack(words));
    check(again.size() == 6 && again[4].text == "caf\u00e9" && near(again[4].start, words[4].start) && near(again[5].end, words[5].end), "words survive being kept");
    check(unpack("rubbish\n12\n12 13\n12 13 \n5 9 fine\n3 4 early\n").size() == 1, "damaged lines are left out");

    auto same = words;
    correct(same, 1, 2, "rode for");
    check(same.size() == 6 && same[1].text == "rode" && same[2].start == words[2].start, "as many words keep their times");
    auto more = words;
    correct(more, 2, 2, " all the  way to ");
    check(more.size() == 9 && more[2].start == words[2].start && near(more[5].end, words[2].end) && more[3].start > more[2].start, "more words share the time");
    correct(more, 0, 8, "");
    check(more.empty(), "no words is fine too");

    // Cuts fall in the pauses, and a view after the last word stays.
    const std::vector<Word> spread{{1, 1.3, "a"}, {1.34, 1.6, "b"}, {3, 3.3, "c"}};
    check(near(cutBefore(spread, 1), 1.32, 1e-6) && near(cutBefore(spread, 2), 2.9, 1e-6), "before a word");
    check(near(cutAfter(spread, 0), 1.32, 1e-6) && near(cutAfter(spread, 1), 2.1, 1e-6) && near(cutAfter(spread, 2), 3.8, 1e-6), "after a word");

    // Captions.
    const CaptionShape usual;
    auto speech = say("We left early this morning, because the pass gets busy. Then it rained. The road was still wet when we came down on the other side of the mountain and stopped for lunch.", 2);
    const auto later = say("Look at that!", 30);
    speech.insert(speech.end(), later.begin(), later.end());
    for (const CaptionShape& shape : {usual, CaptionShape{42, 1, 1000}, CaptionShape{20, 1, 3}, CaptionShape{24, 2, 1000}}) {
        const auto captions = captionsOf(speech, shape, 60);
        std::string all;
        for (size_t i = 0; i < captions.size(); ++i) {
            const Caption& c = captions[i];
            size_t from = 0;
            int lines = 0;
            for (size_t cut = 0; cut != std::string::npos; from = cut + 1, ++lines) {
                cut = c.text.find('\n', from);
                check(int(std::min(cut, c.text.size()) - from) <= shape.letters, "a line fits: " + QString::fromStdString(c.text));
            }
            check(lines == c.lines && lines <= shape.lines && c.end > c.start, "lines");
            check(i == 0 || c.start >= captions[i - 1].end, "one after the other");
            all += (all.empty() ? "" : " ") + c.text;
        }
        std::replace(all.begin(), all.end(), '\n', ' ');
        std::string said;
        for (const Word& w : speech) said += (said.empty() ? "" : " ") + w.text;
        check(all == said, "every word shows once");
        check(captions.back().text == "Look at that!" && near(captions.back().start, 30) && captions.back().end < 33, "a pause starts a new one, which goes away after it");
    }
    const auto captions = captionsOf(speech, usual, 60);
    check(captions[0].text == "We left early this morning,\nbecause the pass gets busy.", "breaks at the end of a sentence: " + QString::fromStdString(captions[0].text));
    check(captionsOf({}, usual, 10).empty(), "silence has none");
    const auto shortest = captionsOf({{1, 1.2, "Yes."}}, usual, 60);
    check(shortest.size() == 1 && near(shortest[0].end, 2), "stays long enough to read");
    check(subtitleFile(captionsOf({{3661.5, 3662.5, "Hi."}}, usual, 9999)) == "1\n01:01:01,500 --> 01:01:02,850\nHi.\n\n", "subtitle file");
}

// A small web server that hands out one file, and hangs up half way the first time.
class Host : public QTcpServer {
public:
    QByteArray body;
    bool breaks = true, carriesOn = true;
    int asked = 0, resumed = 0;
    Host() {
        listen(QHostAddress::LocalHost);
        connect(this, &QTcpServer::newConnection, this, [this] {
            QTcpSocket* s = nextPendingConnection();
            connect(s, &QTcpSocket::readyRead, this, [this, s] {
                const QByteArray request = s->readAll();
                ++asked;
                qsizetype from = 0;
                if (const auto at = request.toLower().indexOf("range: bytes="); at >= 0 && carriesOn) from = request.mid(at + 13).split('-')[0].toLongLong(), ++resumed;
                const QByteArray rest = body.mid(from);
                s->write("HTTP/1.1 " + QByteArray(from ? "206 Partial Content" : "200 OK") + "\r\nContent-Length: " + QByteArray::number(rest.size()) + "\r\nConnection: close\r\n\r\n");
                s->write(breaks ? rest.left(rest.size() / 2) : rest);
                breaks = false;
                s->disconnectFromHost();
            });
        });
    }
    QUrl url() const { return QUrl(QString("http://127.0.0.1:%1/").arg(serverPort())); }
};

static void fetching() {
    QByteArray body(3'000'000, 0);
    std::mt19937 dice(3);
    for (char& c : body) c = char(dice());
    const auto hash = QCryptographicHash::hash(body, QCryptographicHash::Sha256).toHex();
    for (const bool carriesOn : {true, false}) {
        QTemporaryDir folder;
        Host host;
        host.body = body;
        host.carriesOn = carriesOn;
        const std::vector<ReaderFiles::File> list{{"model.onnx", body.size(), hash}};
        ReaderFiles files(list, host.url(), folder.filePath("speech"));
        check(!files.ready(), "nothing there yet");
        const auto done = [&] { return QTest::qWaitFor([&] { return !files.fetching(); }, 20000); };
        files.fetch();
        check(done() && !files.ready() && !files.problem().isEmpty(), "a broken connection is reported");
        files.fetch();
        check(done() && files.ready() && files.problem().isEmpty(), "the second try finishes: " + files.problem());
        check(host.resumed == (carriesOn ? 1 : 0), "and carries on where it was");
        QFile got(folder.filePath("speech/model.onnx"));
        check(got.open(QIODevice::ReadOnly) && got.readAll() == body, "the file is whole");
        check(ReaderFiles(list, host.url(), folder.filePath("speech")).ready(), "and still there next time");
    }
    QTemporaryDir folder;
    Host host;
    host.breaks = false;
    host.body = QByteArray(body).replace(100, 1, "x").replace(101, 1, "y");
    ReaderFiles files({{"model.onnx", body.size(), hash}}, host.url(), folder.path());
    files.fetch();
    check(QTest::qWaitFor([&] { return !files.fetching(); }, 20000) && !files.ready() && !files.problem().isEmpty(), "a damaged file is refused");
    check(!QFile::exists(folder.filePath("model.onnx")) && !QFile::exists(folder.filePath("model.onnx.part")), "and thrown away");
}

static void reading(const QString& speech, const QString& folder, const std::filesystem::path& reader) {
    QFile file(":/speech/silero_vad_16k.onnx");
    check(file.open(QIODevice::ReadOnly), "the speech finder");
    const QByteArray finder = file.readAll();
    std::atomic<bool> cancel{false};
    std::string error;
    const auto voice = SoundFile::read(speech.toStdString(), cancel, error);
    if (!voice) return check(false, "the test's speech");
    // The three sentences in 30 seconds, clean and with hiss and rumble as loud as the voice.
    const int64_t each = 4 * SoundFile::kRate, gap = 8 * SoundFile::kRate;
    const auto place = [&](int64_t i) -> double {
        const int64_t k = i - 6 * SoundFile::kRate;
        if (k < 0 || k / gap > 2 || k % gap >= each) return 0;
        return voice->samples[size_t(std::min((k / gap) * each + k % gap, voice->length() - 1)) * 2];
    };
    double power = 0;
    for (int64_t i = 0; i < voice->length(); ++i) power += std::pow(voice->samples[size_t(i) * 2], 2.0);
    const double loud = std::sqrt(power / double(voice->length()));
    for (const double noise : {0.0, 1.0}) {
        std::mt19937 dice(1);
        double low = 0;
        std::vector<double> bed(size_t(30 * SoundFile::kRate));
        double sum = 0;
        for (double& b : bed) {
            const double x = double(dice()) / 2147483648.0 - 1;
            low += 0.01 * (x - low);
            b = 12 * low + 0.1 * x;
            sum += b * b;
        }
        const double level = noise * loud / std::sqrt(sum / double(bed.size()));
        const auto name = (folder + "/ride.wav").toStdString();
        writeWav(name, int64_t(bed.size()), [&](int64_t i) { return int16_t(std::clamp((place(i) + level * bed[size_t(i)]) * 0.4, -32000.0, 32000.0)); });
        double most = 0;
        QElapsedTimer clock;
        clock.start();
        const auto words = readSpeech(name, reader, {finder.constData(), size_t(finder.size())}, cancel, [&](double p) { most = p; }, error);
        if (!words) return check(false, "reads: " + QString::fromStdString(error));
        std::string text;
        for (const Word& w : *words) text += (text.empty() ? "" : " ") + w.text;
        std::printf("noise %.0f times the voice, %lld ms: %s\n", noise, static_cast<long long>(clock.elapsed()), text.c_str());
        for (const auto& [sentence, at] : {std::pair{"family troubles were just beginning.", 6.0}, {"we shall get there some day.", 14.0}, {"had beef for supper that night.", 22.0}}) {
            check(text.find(sentence) != std::string::npos, QString("understands \"%1\"").arg(sentence));
            const auto first = std::find_if(words->begin(), words->end(), [&, at = at](const Word& w) { return w.start > at - 1; });
            check(first != words->end() && first->start > at - 0.3 && first->start < at + 0.7, QString("knows when it was said: about %1 s").arg(at));
        }
        check(most > 0.99, "says how far it is");
    }
    cancel = true;
    check(!readSpeech((folder + "/ride.wav").toStdString(), reader, {finder.constData(), size_t(finder.size())}, cancel, [](double) {}, error) && error.empty(), "stops quietly");
    cancel = false;
    check(!readSpeech((folder + "/none.wav").toStdString(), reader, {finder.constData(), size_t(finder.size())}, cancel, [](double) {}, error) && !error.empty(), "says when it can't");
}

static void wholeThing(const QString& clip, const QString& folder, bool real) {
    QQuickWindow window;
    window.resize(800, 450);
    auto* view = new SphereView(window.contentItem());
    view->setSize({800, 450});
    window.show();
    check(QTest::qWaitForWindowExposed(&window), "window");
    Player player;
    player.setView(view);
    Project project(&player);
    Transcript transcript(&player, &project);
    project.openAsVideo(QUrl::fromLocalFile(clip));
    const auto ready = [&] { return QTest::qWaitFor([&] { return player.loaded() && !player.loading() && project.timelineReady(); }, 20000); };
    check(ready(), "clip opens");
    if (!player.loaded()) return;
    check(transcript.unread() == 1 && transcript.text().isEmpty(), "nobody has listened yet");
    if (real) {
        transcript.listen();
        check(transcript.running(), "listens");
        check(QTest::qWaitFor([&] { return !transcript.running(); }, 60000) && transcript.unread() == 0, "has listened: " + transcript.message());
        check(transcript.count() == 0 && transcript.message().isEmpty(), "a tone is not speech: " + transcript.text());
        project.undo();
    }

    // Pretend something was said: a word each 0.4 s, from 0.4 s.
    const double whole = project.timelineLength();
    std::vector<Word> words;
    for (const char* w : {"One", "two", "three", "four.", "Five", "six."}) words.push_back({0.4 + 0.4 * double(words.size()), 0.7 + 0.4 * double(words.size()), w});
    check(whole > 2.9, QString("the clip is long enough: %1 s").arg(whole));
    project.setSetting("words.said", QString::fromStdString(pack(words)));
    check(transcript.unread() == 0 && transcript.text() == "One two three four. Five six.", transcript.text());
    const QVariantMap two = transcript.words(5, 6);
    check(two["first"].toInt() == 1 && two["count"].toInt() == 1 && two["text"].toString() == "two" && near(two["start"].toDouble(), 0.8), "finds a word by its place");
    check(transcript.words(3, 9)["count"].toInt() == 2 && transcript.words(3, 3)["first"].toInt() == 0, "and several");
    transcript.goTo(2);
    check(QTest::qWaitFor([&] { return transcript.current() == 2; }, 3000), QString("goes to a word, not to %1").arg(transcript.current()));

    // A title over the last words, to see that it stays with them.
    project.goTo(2.1);
    check(ready(), "there");
    project.addTitle();
    project.setTitle(0, {{"start", 2.1}, {"seconds", 0.5}});

    // Cut "two three": from the pause before it to the pause behind it.
    transcript.cut(1, 2);
    check(ready(), "after the cut");
    check(transcript.text() == "One four. Five six." && project.sectionCount() == 2, transcript.text());
    check(near(project.timelineLength(), whole - 0.8, 0.02), QString("0.8 s shorter: %1").arg(whole - project.timelineLength()));
    check(near(transcript.word(1)["start"].toDouble(), 1.6 - 0.8, 0.02), "the next word follows");
    check(near(project.titles()[0].toMap()["start"].toDouble(), 2.1 - 0.8, 0.02), "the title came along");
    check(project.sectionIndex() == 1 && near(project.now(), 0.75, 0.06), QString("the playhead is at the cut: %1").arg(project.now()));
    project.undo();
    check(ready() && project.sectionCount() == 1 && transcript.text() == "One two three four. Five six." && near(project.titles()[0].toMap()["start"].toDouble(), 2.1), "one undo takes it all back");

    // A section that changes speed on the way keeps doing so, and the pieces add up.
    project.setSpeed(1, 2);
    const double before = project.timelineLength();
    const double from = transcript.word(1)["start"].toDouble(), to = transcript.word(3)["start"].toDouble();
    transcript.cut(1, 2);
    check(ready() && project.sectionCount() == 2, "cuts a section with a speed");
    const auto& s = project.state().sections;
    check(s[0].speed.start == 1 && s[1].speed.end == 2 && s[0].speed.end < s[1].speed.start && s[0].speed.end > 1, "the speed goes on as it did");
    check(near(before - project.timelineLength(), to - from, 0.02), QString("%1 s went, not %2").arg(to - from).arg(before - project.timelineLength()));
    project.undo();
    project.undo();
    check(ready(), "back again");

    // A cut from one section into the next, and the whole of one.
    project.goTo(1.4);
    check(ready(), "there");
    project.split();
    check(ready() && project.sectionCount() == 2 && transcript.count() == 6, "splitting changes no words");
    check(transcript.words(0, 7)["together"].toBool() && transcript.words(4, 14)["together"].toBool(), "words of one clip can be corrected together");
    transcript.cut(2, 3);
    check(ready() && project.sectionCount() == 2 && transcript.text() == "One two Five six.", "across a cut: " + transcript.text());
    project.undo();
    check(ready() && !project.cutOut(0, 100) && project.sectionCount() == 2, "something always stays");
    transcript.cut(0, 5);
    check(ready() && transcript.count() == 0 && project.timelineLength() > 0.2, "all the words can go, but not all the pictures");
    project.undo();
    project.undo();
    check(ready() && project.sectionCount() == 1, "as it was");

    // Corrections show wherever the clip is used.
    transcript.correct(1, 2, "to three");
    check(transcript.text() == "One to three four. Five six.", transcript.text());
    transcript.correct(4, 5, "");
    check(transcript.text() == "One to three four.", transcript.text());
    project.undo();
    project.undo();

    // Captions: as titles in the right place, in the project file, and as a file of their own.
    check(transcript.captionTitles(project.aspect()).empty() && transcript.captionCount() == 1, QString("%1 captions, not shown").arg(transcript.captionCount()));
    project.setCaptions({{"show", true}, {"rise", 10}, {"size", 6}, {"back", 2}});
    const auto shown = transcript.captionTitles(project.aspect());
    check(shown.size() == 1 && shown[0].text == "One two three four. Five six." && near(shown[0].start, 0.4) && shown[0].back == TitleBack::Box, "show as titles");
    if (!shown.empty()) check(near(titleBox(shown[0], project.aspect()).bottom(), 0.9, 1e-3), "as high as asked");
    const auto tall = transcript.captionTitles(9.0 / 16);
    check(!tall.empty() && std::all_of(tall.begin(), tall.end(), [](const Title& t) { const QRectF b = titleBox(t, 9.0 / 16); return b.left() >= 0 && b.right() <= 1; }), "and fit an upright picture");
    project.setSpeed(8, 8);
    check(transcript.captionTitles(project.aspect()).empty(), "none where speech is too fast to follow");
    project.undo();
    const QString file = folder + "/words.360project";
    check(project.saveAs(QUrl::fromLocalFile(file)), "saves");
    QString error;
    const auto loaded = loadProject(file, error);
    check(loaded && loaded->captions == project.state().captions && loaded->sections == project.state().sections, "the project file holds words and captions: " + error);
    check(transcript.saveSubtitles(QUrl::fromLocalFile(folder + "/words")), "saves subtitles");
    QFile srt(folder + "/words.srt");
    check(srt.open(QIODevice::ReadOnly) && srt.readAll().startsWith("1\n00:00:00,400 --> 00:00:0"), "as an .srt file");

    // A clip on its own: words mark the part to use.
    project.lookAt(0);
    check(ready() && project.previewing(), "looks at the clip");
    if (transcript.count() == 0) project.setSetting("words.said", QString::fromStdString(pack(words)));
    transcript.mark(4, 5);
    check(near(project.trimStart(), 1.7, 0.02) && near(project.trimEnd(), 2.7 + 0.6, 0.35), QString("marks %1 to %2").arg(project.trimStart()).arg(project.trimEnd()));
}

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    QGuiApplication app(argc, argv);
    if (argc < 2) return 2;
    QTemporaryDir folder;
    plain();
    fetching();
    const bool real = qEnvironmentVariableIsSet("E360_WORDS_DIR");
    if (real) reading(E360_SPEECH_SOUND, folder.path(), ReaderFiles().folder());
    else std::printf("NOT TESTED: the speech reader itself. Fetch it with tools/get_speech_reader.py and set E360_WORDS_DIR.\n");
    wholeThing(argv[1], folder.path(), real);
    std::printf("%s\n", failures ? "FAILED" : "OK");
    return failures != 0;
}
