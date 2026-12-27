#include "words/SubtitleTest.h"

#include "words/ReaderFiles.h"
#include "words/SpeechReader.h"

#include <QElapsedTimer>
#include <QFile>
#include <cstdio>

namespace e360 {

int runSubtitles(const QString& clip, const QString& subtitles) {
    QFile out(subtitles), finder(":/speech/silero_vad_16k.onnx");
    const ReaderFiles files;
    if (!out.open(QIODevice::WriteOnly) || !finder.open(QIODevice::ReadOnly)) return 1;
    const QByteArray model = finder.readAll();
    const std::atomic<bool> cancel{false};
    std::string error = files.ready() ? "" : "The speech reader has not been downloaded yet.";
    std::optional<std::vector<Word>> words;
    QElapsedTimer clock;
    clock.start();
    if (files.ready()) words = readSpeech(std::filesystem::path(clip.toStdU16String()), files.folder(), {model.constData(), size_t(model.size())}, cancel, [](double) {}, error);
    if (!words) {
        out.write(QByteArray::fromStdString(error + "\n"));
        return 1;
    }
    out.write(QByteArray::fromStdString(subtitleFile(captionsOf(*words, {}, 1e9))));
    std::printf("%zu words in %.1f s\n", words->size(), double(clock.elapsed()) / 1000);
    return 0;
}

}  // namespace e360
