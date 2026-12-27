#include "speech/SpeechTest.h"

#include "speech/Director.h"

#include <QElapsedTimer>
#include <QFile>
#include <QTextStream>
#include <filesystem>

namespace e360 {

int runSpeechTest(const QStringList& files, const QString& report) {
    QFile out(report), model(":/speech/silero_vad_16k.onnx");
    if (files.isEmpty() || !out.open(QIODevice::WriteOnly | QIODevice::Text) || !model.open(QIODevice::ReadOnly)) return 1;
    const QByteArray bytes = model.readAll();
    QTextStream text(&out);
    int failed = 0;
    for (const QString& file : files) {
        QElapsedTimer clock;
        clock.start();
        std::string error;
        const std::atomic<bool> cancel{false};
        const auto heard = findSpeech(std::filesystem::path(file.toStdU16String()), {bytes.constData(), size_t(bytes.size())}, cancel, [](double) {}, error);
        text << file << "\n";
        if (!heard) {
            text << "Failed: " << QString::fromStdString(error) << "\n";
            ++failed;
            continue;
        }
        text << "Listened to " << double(heard->size()) * kHeardStep << " s in " << double(clock.elapsed()) / 1000 << " s\n";
        for (const double sensitivity : {0.2, 0.5, 0.8}) {
            const auto found = speechIn(*heard, sensitivity);
            text << "Sensitivity " << sensitivity << ": " << found.size() << " stretches\n";
            for (const Speech& w : found) text << "  " << w.start << " to " << w.end << "\n";
        }
    }
    return failed ? 1 : 0;
}

}  // namespace e360
