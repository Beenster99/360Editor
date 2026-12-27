#include "app/ToolTest.h"

#include "app/Session.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QTimer>

namespace e360 {

bool runToolTest(Session& session, const QString& tool, const QString& file) {
    struct Tool {
        std::function<bool()> ready, running, failed;
        std::function<void()> start;
        std::function<QString()> message;
    };
    Session* s = &session;
    Tool t;
    if (tool == "moves")
        t = {[s] { return s->reframe.ready(); }, [s] { return s->reframe.running(); }, [s] { return s->reframe.failed(); }, [s] { s->reframe.suggest(); },
             [s] { return s->reframe.message() + "\nThere was: " + s->reframe.found() + (s->reframe.onProcessor() ? "\nRan on the processor" : "\nRan on the graphics card"); }};
    else if (tool == "travel")
        t = {[s] { return s->travel.ready(); }, [s] { return s->travel.running(); }, [s] { return s->travel.failed(); }, [s] { s->travel.find(); },
             [s] { return s->travel.message(); }};
    else if (tool == "even")
        t = {[s] { return s->colors.clipCount() > 1; }, [s] { return s->colors.evening(); }, [] { return false; }, [s] { s->colors.evenOut(false); },
             [s] {
                 QString text;
                 for (const QVariant& clip : s->colors.clips())
                     for (const auto& [name, value] : clip.toMap().asKeyValueRange())
                         if (name != "picture") text += name + ": " + value.toString() + "\n";
                 return text;
             }};
    else
        return false;

    struct Run {
        QElapsedTimer clock;
        bool begun = false;
    };
    auto* timer = new QTimer(s);
    QObject::connect(timer, &QTimer::timeout, s, [s, t, file, timer, run = std::make_shared<Run>()] {
        const auto finish = [&](const QString& report, bool ok) {
            timer->stop();
            QFile out(file + ".txt");
            ok = out.open(QIODevice::WriteOnly | QIODevice::Text) && out.write(report.toUtf8()) > 0 && s->project.saveCopy(file) && ok;
            QCoreApplication::exit(ok ? 0 : 1);
        };
        if (!s->player.error().isEmpty()) return finish(s->player.error() + "\n", false);
        if (!run->begun) {
            if (!s->player.loaded() || !s->player.settled() || !t.ready()) return;
            run->begun = true;
            run->clock.start();
            t.start();
        }
        if (!t.running()) finish(QString("Took %1 s\n").arg(double(run->clock.elapsed()) / 1000, 0, 'f', 1) + t.message() + "\n", !t.failed());
    });
    timer->start(50);
    return true;
}

}  // namespace e360
