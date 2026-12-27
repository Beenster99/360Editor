#include "highlights/HighlightTest.h"

#include "highlights/Picker.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QTextStream>

namespace e360 {

int runHighlightTest(const QStringList& files, const QString& report, bool processor) {
    QFile out(report), model(":/speech/silero_vad_16k.onnx");
    if (files.isEmpty() || !out.open(QIODevice::WriteOnly | QIODevice::Text) || !model.open(QIODevice::ReadOnly)) return 1;
    const QByteArray bytes = model.readAll();
    const QString models = qEnvironmentVariable("E360_TRACKER_DIR", QCoreApplication::applicationDirPath() + "/tracker");
    QTextStream text(&out);
    std::unique_ptr<ThingFinder> finder;
    int failed = 0;
    for (const QString& file : files) {
        QElapsedTimer clock;
        clock.start();
        const auto clip = std::filesystem::path(file.toStdU16String());
        const std::atomic<bool> cancel{false};
        std::string error;
        std::shared_ptr<const Stabilizer> motion;
        if (const auto sphere = readDjiSphereModel(clip, {}, error)) motion = Stabilizer::load(clip, sphere->camera, error);
        const double motionTook = double(clock.elapsed()) / 1000;
        const auto seen = scout({clip, std::filesystem::path(models.toStdU16String()), {bytes.constData(), size_t(bytes.size())}, {}, motion, processor}, finder, cancel, [](double) {}, error);
        text << file << "\n";
        if (!seen) {
            text << "Failed: " << QString::fromStdString(error) << "\n";
            ++failed;
            continue;
        }
        text << "Looked through " << seen->duration << " s in " << double(clock.elapsed()) / 1000 << " s, " << motionTook << " s of it for the motion data ("
             << (motion ? "found" : "none") << "), on: " << QString::fromStdString(finder->device()) << "\n";
        const char* names[kReasonCount] = {"bends", "company", "speech", "sound", "scenery"};
        for (const Subject& s : seen->company) text << "  someone, kind " << int(s.kind) << ", " << s.start() << " to " << s.end() << "\n";
        const auto worth = worthOf(*seen);
        for (int r = 0; r < kReasonCount; ++r) {
            text << "  " << names[r] << " for each 5 s:";
            for (size_t k = 0; k < worth[size_t(r)].size(); k += size_t(5 / kMomentStep))
                text << " " << qRound(100 * *std::max_element(worth[size_t(r)].begin() + ptrdiff_t(k), worth[size_t(r)].begin() + ptrdiff_t(std::min(worth[size_t(r)].size(), k + size_t(5 / kMomentStep)))));
            text << "\n";
        }
        for (const Moment& m : pickMoments({&*seen}, {})) text << "  moment " << m.start << " to " << m.end << ": " << names[int(m.why)] << ", " << qRound(m.worth * 100) << "\n";
    }
    return failed ? 1 : 0;
}

}  // namespace e360
