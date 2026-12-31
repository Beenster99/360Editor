#include "speech/SpeechTest.h"

#include "speech/Director.h"
#include "speech/Speakers.h"

#include <QCoreApplication>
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
        // As if there were two people, whether there are or not.
        const std::filesystem::path models(qEnvironmentVariable("E360_TRACKER_DIR", QCoreApplication::applicationDirPath() + "/tracker").toStdU16String());
        clock.restart();
        const auto looks = findVoices(std::filesystem::path(file.toStdU16String()), speechIn(*heard, 1), models / "speakers.onnx", cancel, [](double) {}, error);
        if (!looks) {
            text << "Voices not told apart: " << QString::fromStdString(error) << "\n";
            ++failed;
            continue;
        }
        const double seconds = double(clock.elapsed()) / 1000;
        const Conversation talk = tellApart(speechIn(*heard, 0.5), *heard, *looks, {});
        double side = 0;
        for (const VoiceLook& l : *looks) side = std::max(side, double(std::abs(l.side)));
        text << "Told voices apart in " << seconds << " s. Likeness " << talk.alike << (talk.alike > kSameVoice ? " (probably one person)" : " (two people)")
             << ". The two microphones differ by up to " << side << " dB\n";
        for (const Speech& w : talk.speech) text << "  " << w.start << " to " << w.end << " person " << w.who + 1 << "\n";
    }
    return failed ? 1 : 0;
}

}  // namespace e360
