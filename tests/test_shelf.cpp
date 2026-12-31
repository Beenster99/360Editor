// The media base: everything that is imported lands there and nowhere else, and it can be searched, narrowed down and sorted.
#include "Wav.h"
#include "project/MediaShelf.h"
#include "project/Project.h"

#include <QDateTime>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QScopeGuard>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>
#include <cstdio>

using namespace e360;

static int failures = 0;
static void check(bool ok, const QString& what) {
    if (ok) return;
    ++failures;
    std::printf("FAIL %s\n", qPrintable(what));
}

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    if (argc < 2) return 2;
    app.setOrganizationName("360Editor-test");
    app.setApplicationName(QString("shelf-%1").arg(app.applicationPid()));
    const auto forget = qScopeGuard([] { QSettings().clear(); });

    check(nameBefore("clip 9.mp4", "Clip 10.mp4") && !nameBefore("Clip 10.mp4", "clip 9.mp4"), "9 comes before 10");
    check(nameBefore("a", "B") && nameBefore("a", "a1") && nameBefore("DJI_0009_a", "DJI_0009_b"), "letters, and what is longer");
    check(!nameBefore("a007", "A7") && !nameBefore("A7", "a007"), "the same to a person");

    QTemporaryDir dir;
    const auto url = [&](const QString& name) { return QUrl::fromLocalFile(dir.filePath(name)); };
    const auto dated = [&](const QString& name, int day) {
        QFile f(dir.filePath(name));
        check(f.open(QIODevice::ReadWrite) && f.setFileTime(QDateTime({2026, 9, day}, {12, 0}), QFileDevice::FileModificationTime), "a date for " + name);
    };
    const QString clip = QString::fromLocal8Bit(argv[1]);
    QImage flat(640, 480, QImage::Format_RGB888), round(1024, 512, QImage::Format_RGB888);
    flat.fill(Qt::darkGreen);
    round.fill(Qt::darkBlue);
    check(flat.save(dir.filePath("pic 10.bmp")) && round.save(dir.filePath("Pic 9.jpg")), "photos");
    writeWav(dir.filePath("b song.wav").toStdU16String(), 48000 * 7, [](int64_t i) { return int16_t(i % 100 * 100); });
    writeWav(dir.filePath("a song.wav").toStdU16String(), 48000 * 3, [](int64_t i) { return int16_t(i % 100 * 100); });
    dated("pic 10.bmp", 3);
    dated("Pic 9.jpg", 4);
    dated("b song.wav", 2);
    dated("a song.wav", 5);

    Player player;
    Project project(&player);
    MediaShelf shelf(&project);
    const auto names = [&] {
        QStringList out;
        for (const QVariant& v : shelf.items()) out << v.toMap()["name"].toString();
        return out.join(", ");
    };
    const auto read = [&] {
        return QTest::qWaitFor([&] {
            const auto all = project.media() + project.sounds();
            return std::all_of(all.begin(), all.end(), [](const QVariant& v) { return v.toMap()["length"].toDouble() > 0 || !v.toMap()["problem"].toString().isEmpty(); });
        }, 20000);
    };
    check(shelf.total() == 0 && !shelf.narrowed(), "begins empty");

    // The very first import, of each kind.
    project.importClips({QUrl::fromLocalFile(clip)});
    check(read() && project.mediaCount() == 1 && project.sectionCount() == 0 && project.previewing(), "the first clip goes in the media base and not on the timeline");
    check(!project.canUndo() && !project.dirty(), "and nothing counts as changed");
    project.importClips({url("pic 10.bmp"), url("b song.wav"), url("Pic 9.jpg"), url("a song.wav")});
    check(read() && project.mediaCount() == 3 && project.sounds().size() == 2 && project.sectionCount() == 0 && project.musics().empty(), "nor do photos, sound or anything that comes later");
    check(project.media()[1].toMap()["photo"].toBool() && project.media()[1].toMap()["problem"].toString().isEmpty(), "a .bmp is a photo: " + project.media()[1].toMap()["problem"].toString());
    const QString own = QFileInfo(clip).fileName();
    check(names() == own + ", pic 10.bmp, Pic 9.jpg, b song.wav, a song.wav", "as imported: " + names());

    // Sorted.
    shelf.setOrder("name");
    check(names() == QStringList({"a song.wav", "b song.wav", "Pic 9.jpg", "pic 10.bmp", own}).join(", "), "by name: " + names());
    shelf.setBackwards(true);
    check(names().startsWith(own) && names().endsWith("a song.wav"), "backwards: " + names());
    shelf.setBackwards(false);
    shelf.setOrder("kind");
    check(names() == own + ", Pic 9.jpg, pic 10.bmp, a song.wav, b song.wav", "by kind: " + names());
    shelf.setOrder("length");
    check(names().startsWith("Pic 9.jpg, pic 10.bmp") && names().indexOf("a song") < names().indexOf("b song"), "by length, photos having none: " + names());
    shelf.setOrder("date");
    check(names().remove(own + ", ").remove(", " + own) == "b song.wav, pic 10.bmp, Pic 9.jpg, a song.wav", "by date: " + names());
    shelf.setOrder("nonsense");
    check(shelf.order() == "date", "an unknown order is refused");
    for (const QVariant& v : shelf.items()) {
        const int i = v.toMap()["index"].toInt();
        check(i < 0 ? v.toMap()["kind"] == "sound" : project.media()[i].toMap()["name"] == v.toMap()["name"], "each still knows which clip it is");
    }

    // Narrowed down.
    shelf.setOnly("photo");
    check(shelf.count() == 2 && shelf.total() == 5 && shelf.narrowed(), "only photos: " + names());
    shelf.setSearch(" PIC  9");
    check(names() == "Pic 9.jpg", "and only those with these words: " + names());
    shelf.setOnly("sound");
    check(shelf.count() == 0, "nothing fits");
    shelf.showAll();
    check(shelf.count() == 5 && shelf.search().isEmpty() && !shelf.narrowed(), "all again");
    shelf.setOnly("unused");
    project.addToTimeline(0);
    check(shelf.count() == 4 && project.sectionCount() == 1 && !project.previewing(), "what is used goes, and the first clip on the timeline shows there");
    shelf.setOnly("photo");
    writeWav(dir.filePath("new.wav").toStdU16String(), 48000, [](int64_t) { return int16_t(0); });
    project.importClips({url("new.wav")});
    check(read() && !shelf.narrowed() && names().contains("new.wav"), "what is new is never hidden");
    shelf.setOnly("sound");
    project.setSetting("volume", 0.5);
    check(shelf.only() == "sound", "other changes leave the choice alone");
    project.importClips({url("gone.mp4")});
    check(read() && !shelf.narrowed() && shelf.items().size() == 7, "nor is what can't be opened");
    shelf.setOnly("broken");
    check(names() == "gone.mp4", "which can be found: " + names());
    shelf.setOnly("sphere");
    check(names() == own, "360 video: " + names());

    // Remembered, except for what would hide things.
    shelf.setLook("small");
    shelf.setBackwards(true);
    const MediaShelf later(&project);
    check(later.look() == "small" && later.order() == "date" && later.backwards() && !later.narrowed(), "the next run looks the same, with everything in sight");

    project.openAll({url("a song.wav"), QUrl::fromLocalFile(clip)});
    check(read() && shelf.total() == 2 && project.sectionCount() == 0 && !shelf.narrowed(), "another project has its own");
    std::puts(failures ? "FAILED" : "ok");
    return failures ? 1 : 0;
}
