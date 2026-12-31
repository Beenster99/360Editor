// What is written down about each run, and above all what is left of one that crashed. Runs itself again to crash.
#include "app/Journal.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QTemporaryDir>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include <thread>

using namespace e360;

static int failures = 0;
static void check(bool ok, const QString& what) {
    if (ok) return;
    ++failures;
    std::printf("FAIL %s\n", qPrintable(what));
}

static volatile int* g_nowhere = nullptr;

#ifdef _MSC_VER
#pragma warning(disable : 4717)
#endif
static int deeper(int n) {  // until there is no more room
    volatile char space[4096];
    space[n % 4096] = char(n);
    return deeper(n + 1) + space[(n + 1) % 4096];
}

static void crash(const QString& how) {
    if (how == "pointer") *g_nowhere = 1;
    if (how == "fatal") qFatal("It can't go on");
    if (how == "thrown") std::thread([] { throw std::runtime_error("nobody catches this"); }).join();
    if (how == "deep") std::exit(deeper(0));
}

static QString last(const QString& folder) {
    const QDir dir(folder);
    const QStringList names = dir.entryList({"run-*.txt"}, QDir::Files, QDir::Name);
    QFile f(dir.filePath(names.value(names.size() - 1)));
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
}

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    if (argc > 3 && QString(argv[1]) == "--crash") {
        Journal journal;
        journal.start(QString::fromLocal8Bit(argv[3]), "360Editor test");
        qWarning("About to go wrong");
        crash(argv[2]);
        return 0;
    }
    QTemporaryDir dir;
    const QString folder = dir.filePath("journal");
    for (const QString how : {"pointer", "fatal", "thrown", "deep"}) {
        QProcess run;
        run.setProcessChannelMode(QProcess::MergedChannels);
        run.start(app.applicationFilePath(), {"--crash", how, folder});
        check(run.waitForFinished(60000), how + ": ends");
        check(run.exitStatus() == QProcess::CrashExit || run.exitCode() != 0, how + ": badly");
        const QString text = last(folder);
        const qsizetype at = text.indexOf("\nCRASHED: ");
        std::printf("%s: %s\n", qPrintable(how), qPrintable(text.mid(at < 0 ? 0 : at + 1, 200).simplified()));
        check(at > 0 && text.contains("warning: About to go wrong") && !text.contains("Closed."), how + ": written down");
        check(text.indexOf("test_journal", at) > 0 && text.count("+0x", Qt::CaseSensitive) > (how == "deep" ? 20 : 2), how + ": with where it was");
        if (how == "fatal") check(text.contains("fatal: It can't go on"), "with the reason");
        Journal journal;
        journal.start(folder, "360Editor test");
        check(journal.crashed(), how + ": the next run knows");
        journal.told();
        check(!journal.crashed(), how + ": and tells once");
    }
    {
        Journal journal;
        journal.start(folder, "360Editor test");
        check(!journal.crashed(), "a run that ended well is nothing to tell");
        for (int i = 0; i < 3; ++i) qWarning("The same again");
        Journal::note("Opened " + QDir::homePath() + "/ride.osv");
        Journal::note("Asked https://example.com/upload?key=secret for more");
        for (int i = 0; i < 9000; ++i) Journal::note(QString("Line %1").arg(i));
        const QString text = last(folder);
        check(text.count("The same again") == 1, "says things once");
        check(text.count('\n') < 6000 && text.contains("The rest is left out"), "and not too many of them");
        const QString report = journal.report();
        check(report.contains("Opened ~/ride.osv") && !report.contains(QDir::homePath()), "the report leaves out the person's folder");
        check(report.contains("https://example.com/upload?...") && !report.contains("secret"), "and what follows an address");
        check(report.count("==== run-") <= 6 && report.contains("CRASHED"), "it has the last few runs");
        check(journal.save(QUrl::fromLocalFile(dir.filePath("report.txt"))) && QFile::exists(dir.filePath("report.txt")), "saves it");
        check(!journal.save(QUrl::fromLocalFile(dir.filePath("nowhere/report.txt"))), "and says when it can't");
    }
    check(last(folder).contains("The rest is left out"), "a full one ends quietly");
    {
        // The computer's clock was put back since the last run, as it is every autumn.
        const QString later = dir.filePath("later");
        QDir().mkpath(later);
        QFile f(QDir(later).filePath("run-" + QDateTime::currentDateTime().addSecs(3600).toString("yyyyMMdd-HHmmss-zzz") + "-1.txt"));
        check(f.open(QIODevice::WriteOnly) && f.write("before\nCRASHED: test\n") > 0, "writes a run");
        f.close();
        for (int i = 0; i < 3; ++i) {
            Journal journal;
            journal.start(later, "360Editor test");
            check(journal.crashed() == (i == 0), QString("clock put back, run %1: tells of the crash only once").arg(i));
            Journal::note(QString("Run %1").arg(i));
            check(last(later).contains(QString("Run %1").arg(i)), QString("clock put back, run %1: is the newest").arg(i));
        }
    }
    std::printf("%s\n", failures ? "FAILED" : "OK");
    return failures != 0;
}
