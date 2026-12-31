// The AI features with a stand-in for the services: what is sent, what becomes of the answers, and what happens when things go
// wrong. Nothing here goes to the internet or costs anything. Needs a display.
#include "app/Session.h"
#include "assistant/Briefing.h"
#include "FakeServer.h"

#include <QBuffer>
#include <QGuiApplication>
#include <QImage>
#include <QJsonArray>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>
#include <cmath>
#include <cstdio>

using namespace e360;

static int failures = 0;
static void check(bool ok, const QString& what) {
    if (ok) return;
    ++failures;
    std::printf("FAIL %s\n", qPrintable(what));
}
static bool near(double a, double b, double by = 0.02) { return std::abs(a - b) <= by; }
template <class F> static bool until(F&& f, int ms = 20000) { return QTest::qWaitFor(std::forward<F>(f), ms); }

static QJsonObject key(double time, double pan, double tilt = 0, const char* look = "flat", const char* move = "smooth") {
    return {{"time", time}, {"pan", pan}, {"tilt", tilt}, {"roll", 0}, {"look", look}, {"fov", 90}, {"move", move}};
}
static QJsonObject part(const char* source, int number, double start, double end, const QJsonArray& keys = {}, const QJsonObject& more = {}) {
    QJsonObject o{{"source", source}, {"number", number}, {"start", start}, {"end", end}, {"speed", 1}, {"speed_at_end", 1}, {"keyframes", keys}, {"transition", "none"}, {"transition_seconds", 1}, {"volume", 1}, {"adjust", QJsonArray{}}};
    for (auto i = more.begin(); i != more.end(); ++i) o[i.key()] = i.value();
    return o;
}
static QJsonObject plan(const char* name, const QJsonArray& parts, const QJsonObject& more = {}) {
    QJsonObject o{{"name", name}, {"summary", "Does it."}, {"left_out", ""}, {"parts", parts}, {"keep_titles", true}, {"new_titles", QJsonArray{}}, {"captions", "keep"}, {"fade_out_seconds", 0}};
    for (auto i = more.begin(); i != more.end(); ++i) o[i.key()] = i.value();
    return o;
}
static QJsonObject edits(const QJsonArray& all, const char* answer = "") { return {{"answer", answer}, {"edits", all}}; }

// The service refuses schemas that leave anything open.
static void strict(const QJsonObject& schema, const QString& where) {
    if (schema["type"] == "object") {
        const QJsonObject properties = schema["properties"].toObject();
        check(schema["additionalProperties"] == false && schema["required"].toArray().size() == properties.size(), where + " says exactly what belongs to it");
        for (auto i = properties.begin(); i != properties.end(); ++i) strict(i.value().toObject(), where + '.' + i.key());
    } else if (schema["type"] == "array") strict(schema["items"].toObject(), where + "[]");
    for (const char* no : {"minimum", "maximum", "maxItems", "maxLength"}) check(!schema.contains(QLatin1String(no)), where + " has no " + no);
}

static QString textsOf(const Asked& a) {
    QString all;
    for (const auto& b : a.json()["messages"].toArray()[0].toObject()["content"].toArray()) all += b.toObject()["text"].toString() + '\n';
    return all;
}
static std::vector<QImage> picturesOf(const Asked& a) {
    std::vector<QImage> out;
    for (const auto& b : a.json()["messages"].toArray()[0].toObject()["content"].toArray())
        if (b.toObject()["type"] == "image") out.push_back(QImage::fromData(QByteArray::fromBase64(b.toObject()["source"].toObject()["data"].toString().toLatin1())));
    return out;
}

static void plain() {
    strict(editSchema(), "the edit");
    check(pictureTokens(896, 448) == 512 && pictureTokens(560, 280) == 200, "pictures are whole patches");
    check(near(roughCost({"x", 4, 20, true}, 3500, 1000, 1000), 0.028, 1e-9), "a price");
    check(Account::price(0) == "nothing" && Account::price(0.004) == "less than $0.01" && Account::price(1.234) == "$1.23", "in words");

    const EditPlan odd = readPlan({{"parts", QJsonArray{part("clip", 1, -5, 1e9, {key(1, 9999, 900)}, {{"speed", 1000}, {"transition", "spin"}, {"adjust", QJsonArray{QJsonObject{{"name", "exposure"}, {"value", 99}}, QJsonObject{{"name", "delete everything"}, {"value", 1}}}}})}}});
    check(odd.parts.size() == 1 && odd.parts[0].start == 0 && odd.parts[0].speed == kFastest && odd.parts[0].entrance == Blend::None && odd.parts[0].adjust.size() == 1 && odd.parts[0].adjust[0].second == 3 && odd.parts[0].keys[0].tilt == 90, "impossible values are brought in");
    check(readPlan({}).parts.empty(), "and nothing is nothing");

    const auto times = timesToSee(60);
    check(times.size() == 10 && times.front() == 3 && times.back() == 57, "a picture every six seconds");
    check(timesToSee(2).size() == 1 && timesToSee(36000).size() == 400, "at least one, and not thousands");
    const auto again = unpackSights(packSights({{9, "b"}, {5, ""}, {3, QString::fromUtf8("caf\xc3\xa9")}}));
    check(again.size() == 2 && again[0].time == 3 && again[0].text == QString::fromUtf8("caf\xc3\xa9") && unpackSights("rubbish").empty(), "descriptions survive being kept, and what couldn't be seen is tried again");

    const auto names = [](const std::vector<Chapter>& all) { QStringList out; for (const Chapter& c : all) out << c.name + QString::number(c.start); return out.join(' '); };
    check(names(chaptersThatCount({{2, "A"}, {30.7, "C"}, {15, "B"}, {33, "D"}, {95, "E"}}, 100)) == "A0 B15 C30", "chapters within the rules: " + names(chaptersThatCount({{2, "A"}, {30.7, "C"}, {15, "B"}, {33, "D"}, {95, "E"}}, 100)));
    check(chaptersThatCount({{0, "A"}, {30, "B"}}, 100).empty(), "two are none");
    check(withKeptLines("New.", "Old.\n{chapters}\nMy bike: https://x.y") == "New.\n\n{chapters}\nMy bike: https://x.y" && withKeptLines("New https://x.y", "https://x.y") == "New https://x.y", "links and the place of the chapters stay");
}

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    QGuiApplication app(argc, argv);
    if (argc < 3) return 2;
    app.setOrganizationName("360Editor-test");
    app.setApplicationName(QString("assistant-%1").arg(app.applicationPid()));
    const auto forget = qScopeGuard([] { QSettings().clear(); });
    plain();

    FakeServer claude;
    QTemporaryDir dir;
    Session session;
    Account& ai = session.ai;
    ai.setKeys(std::make_unique<ShortMemory>());  // never the keys of the person whose computer this is
    ai.setServer(claude.url());
    Project& project = session.project;
    WordEdit& edit = session.wordEdit;
    QQuickWindow window;
    window.resize(960, 540);
    SphereView view(window.contentItem());
    view.setSize({960, 540});
    session.player.setView(&view);
    window.show();
    project.openAsVideo(QUrl::fromLocalFile(QString::fromLocal8Bit(argv[1])));
    const auto settled = [&] { return until([&] { return project.timelineReady() && session.player.settled(); }); };
    const auto undo = [&] { settled(); project.undo(); settled(); };
    if (!settled()) return std::printf("FAIL no clip\n"), 1;
    project.importClips({QUrl::fromLocalFile(QString::fromLocal8Bit(argv[2]))});
    if (!until([&] { return project.mediaCount() == 2 && project.facts(project.state().media[1].clip).known; })) return std::printf("FAIL no facts\n"), 1;
    project.addToTimeline(1);
    if (!settled() || project.sectionCount() != 2) return std::printf("FAIL no second clip\n"), 1;
    const double first = project.facts(project.state().media[0].clip).duration, second = project.facts(project.state().media[1].clip).duration;

    // The key.
    edit.ask("Make it shorter");
    check(!edit.running() && claude.asked.empty(), "without a key nothing is sent");
    claude.answer = [](const Asked&) { return Reply{401, R"({"error":{"type":"authentication_error","message":"no"}})"}; };
    ai.useKey("sk-wrong");
    check(ai.checking() && until([&] { return !ai.checking(); }) && !ai.ready() && ai.problem().contains("did not accept"), "a wrong key is refused: " + ai.problem());
    claude.answer = [](const Asked&) { return Reply{200, "{}"}; };
    ai.useKey("  sk-right-\n1234 ");
    check(until([&] { return ai.ready(); }) && ai.problem().isEmpty() && ai.keyEnd() == "1234" && ai.keys().read("claude") == "sk-right-1234", "a right one is kept");
    check(claude.asked.back().path == "/v1/models/claude-opus-5-6" && claude.asked.back().method == "GET" && claude.asked.back().headers["x-api-key"] == "sk-right-1234", "after a look that costs nothing");
    claude.asked.clear();

    // Editing by describing.
    project.addTitle();
    project.setTitle(0, {{"text", "Two"}, {"start", first + 0.2}});
    project.setPublish({}, {{0, "One"}, {first + 0.3, "Two"}});
    const ProjectState own = project.state();
    check(edit.ready() && edit.pictures() >= 2 && edit.current() == -1 && edit.estimate(false) > 0, "ready to ask");
    // The second clip first, at half speed and looking right; then the start of the first, warmer, turning round.
    const QJsonObject swapped = plan("Swapped", {part("section", 2, 0.1, second - 0.1, {key(0, 90, 10)}, {{"speed", 0.5}, {"speed_at_end", 0.5}, {"volume", 0}}),
                                                 part("section", 1, 0, first * 0.6, {key(0, 0), key(first * 0.5, 170, 0, "planet")}, {{"transition", "dissolve"}, {"transition_seconds", 0.4}, {"adjust", QJsonArray{QJsonObject{{"name", "temperature"}, {"value", 0.3}}}}})},
                                     {{"new_titles", QJsonArray{QJsonObject{{"part", 2}, {"at", 0.1}, {"seconds", 1}, {"text", "Hello"}, {"place", "top"}, {"size", 9}}}}, {"fade_out_seconds", 1}, {"captions", "on"}});
    claude.answer = [&](const Asked&) { return said(edits({swapped})); };
    edit.ask("Second clip first");
    check(edit.running() && edit.looking(), "looks at the clips first");
    check(until([&] { return !edit.running(); }) && !edit.failed(), "an answer: " + edit.message());
    check(claude.asked.size() == 1, "one question");
    {
        const Asked& a = claude.asked.back();
        const QJsonObject body = a.json();
        check(a.method == "POST" && a.path == "/v1/messages" && a.headers["anthropic-version"] == "2026-10-21" && a.headers["anthropic-beta"] == "server-side-fallback-2026-07-01", "asked the right way");
        check(body["model"] == "claude-opus-5-6" && body["stream"] == true && body["fallbacks"] == "default" && !body.contains("thinking") && body["output_config"].toObject()["format"].toObject()["type"] == "json_schema", "with the right settings");
        const auto pictures = picturesOf(a);
        check(int(pictures.size()) == int(textsOf(a).count("whole scene:")) && pictures.size() >= 2, "a picture for each caption");
        for (const QImage& p : pictures) check(p.size() == Looker::kLarge, "small pictures only");
        QImage grey = pictures.empty() ? QImage() : pictures[0].convertToFormat(QImage::Format_Grayscale8);
        int low = 255, high = 0;
        for (int x = 0; x < grey.width(); x += 7) low = std::min(low, int(grey.constScanLine(200)[x])), high = std::max(high, int(grey.constScanLine(200)[x]));
        check(high - low > 40, "with something on them");
        const QString text = textsOf(a);
        check(text.contains("Second clip first") && text.contains("Section 2: clip 2") && text.contains("\"Two\""), "the wish and the project");
        check(!text.contains(QFileInfo(QString::fromLocal8Bit(argv[1])).absolutePath()), "but not where the files are");
    }
    check(edit.current() == 0 && project.sectionCount() == 2 && settled(), "the edit is the video");
    {
        const ProjectState& s = project.state();
        check(s.sections[0].clip == own.sections[1].clip && near(s.sections[0].trimStart, 0.1) && s.sections[0].speed.start == 0.5 && project.volumeOf(s.sections[0]) == 0, "its first section");
        check(s.sections[0].track.keys.empty() && s.sections[0].track.still.yaw == 90 && s.sections[0].track.still.pitch == 10, "one keyframe is a view that stays");
        check(s.sections[1].track.keys.size() == 2 && s.sections[1].track.keys[1].pose.wide > 0.9 && s.sections[1].entrance == Blend::Dissolve && s.sections[1].settings["color.temperature"].toDouble() == 0.3, "its second section");
        check(s.titles.size() == 2 && s.titles[0].text == "Two" && near(s.titles[0].start, (0.2 - 0.1) / 0.5), "the title went with its picture: " + QString::number(s.titles.empty() ? -1 : s.titles[0].start));
        check(s.titles.size() == 2 && s.titles[1].text == "Hello" && near(s.titles[1].start, project.startOfSection(1) + 0.1) && s.titles[1].y < 0.3, "a new title");
        check(s.fadeOut == 1 && s.captions.show, "the rest");
        check(s.chapters.size() == 2 && s.chapters[0].start == 0 && s.chapters[0].name == "Two" && near(s.chapters[1].start, project.startOfSection(1)), "chapters too");
        check(edit.cost() > 0 && near(ai.spent(), edit.cost(), 1e-9) && near(edit.cost(), (1000 * 4 + 500 * 20) / 1e6, 1e-9), "what it cost");
    }
    undo();
    check(project.state() == own && edit.current() == -1, "one undo takes it all back");
    settled();
    project.redo();
    check(edit.current() == 0, "and redo brings it again");

    // Follow-up wishes know about the ones before.
    claude.answer = [&](const Asked&) { return said(edits({}, "There is no music to change.")); };
    edit.ask("Now add music");
    check(until([&] { return !edit.running(); }) && edit.failed() && edit.message() == "There is no music to change." && textsOf(claude.asked.back()).contains("Asked: Second clip first"), "an answer in words: " + edit.message());
    undo();

    // Three to compare.
    const QJsonObject shorter = plan("Short", {part("clip", 1, 0, first / 2)}), broken = plan("Broken", {part("clip", 7, 0, 5), part("section", 1, 3, 1)}), longer = plan("Long", {part("section", 1, 0, first), part("section", 2, 0, second), part("section", 1, 0, first)});
    claude.answer = [&](const Asked&) { return said(edits({shorter, broken, longer})); };
    edit.suggest();
    check(until([&] { return !edit.running(); }) && edit.edits().size() == 2 && edit.current() == -1 && project.state() == own, "suggestions change nothing yet, and useless ones are left out");
    check(near(edit.edits()[0].toMap()["seconds"].toDouble(), first / 2) && edit.edits()[1].toMap()["sections"].toInt() == 3, "how long they are");
    edit.use(0);
    check(settled() && edit.current() == 0 && project.sectionCount() == 1, "one of them");
    edit.use(1);
    check(settled() && edit.current() == 1 && project.sectionCount() == 3 && project.state().titles.size() == 1 && near(project.state().titles[0].start, first + 0.2), "another, made from the person's own video");
    edit.use(-1);
    check(settled() && edit.current() == -1 && project.state() == own, "and back to their own");
    undo();
    check(edit.current() == 1, "each change can be undone");
    project.removeSection(0);
    edit.use(0);
    check(edit.current() == -2 && edit.failed() && project.sectionCount() == 2, "nothing the person did since is thrown away: " + edit.message());
    while (!(project.state() == own) && project.canUndo()) undo();
    check(settled(), "back at the start");

    // While Claude thinks, the person may look around or even cut.
    claude.answer = [&](const Asked&) { view.setYaw(33); return said(edits({shorter})); };
    edit.ask("Shorter");
    check(until([&] { return !edit.running(); }) && !edit.failed() && edit.current() == 0 && project.sectionCount() == 1, "looking around doesn't spoil the answer: " + edit.message());
    edit.use(-1);
    check(settled() && project.sectionCount() == 2, "back");
    while (!(project.state() == own) && project.canUndo()) undo();
    claude.answer = [&](const Asked&) { project.removeSection(0); return said(edits({shorter})); };
    edit.ask("Shorter");
    check(until([&] { return !edit.running(); }) && edit.failed() && edit.edits().size() == 1 && project.sectionCount() == 1 && edit.current() == -2, "a cut is not undone by it: " + edit.message());
    undo();
    check(project.state() == own && edit.current() == -1, "after undoing the cut");
    edit.use(0);
    check(settled() && edit.current() == 0, "the answer can still be used");
    undo();

    // When things go wrong.
    int tries = 0;
    const auto fails = [&](const std::function<Reply(const Asked&)>& how, const QString& words, const char* what) {
        tries = 0;
        claude.answer = [&, how](const Asked& a) { ++tries; return how(a); };
        edit.ask("Again");
        check(until([&] { return !edit.running(); }, 40000) && edit.failed() && edit.message().contains(words) && project.state() == own, QString(what) + ": " + edit.message());
    };
    fails([](const Asked&) { return Reply{402, "{}"}; }, "no credit", "no money left");
    check(tries == 1, "is asked once");
    fails([](const Asked&) { return said("{}", "refusal"); }, "declined", "declined");
    fails([](const Asked&) { return said("{\"answer\": \"", "max_tokens"); }, "too long", "too long");
    fails([](const Asked&) { return said("{", "schema_enforcement_failed"); }, "could not be used", "an answer of the wrong shape");
    check(tries == 2 && near(edit.cost(), 2 * (1000 * 4 + 500 * 20) / 1e6, 1e-9), "is asked for twice, and both are counted");
    claude.answer = [&](const Asked&) { return ++tries % 2 ? Reply{529, R"({"error":{"type":"overloaded_error"}})"} : said(edits({shorter})); };
    tries = 0;
    edit.ask("Again");
    check(until([&] { return !edit.running(); }) && tries == 2 && !edit.failed() && project.sectionCount() == 1, "a busy service is tried again");
    undo();
    claude.answer = [](const Asked&) { return Reply{.silent = true}; };
    const auto before = claude.asked.size();
    edit.ask("Again");
    check(until([&] { return claude.asked.size() > before; }), "a slow answer");
    edit.stop();
    check(!edit.running() && !edit.failed() && project.state() == own, "can be stopped");
    check(settled(), "ready to go on");

    // Searching.
    SceneSearch& search = session.sceneSearch;
    search.keepIn(dir.filePath("described"));
    claude.asked.clear();
    claude.answer = [&](const Asked& a) {
        if (textsOf(a).contains("Describe each")) {
            QJsonArray all;
            for (int i = 0; i < int(picturesOf(a).size()); ++i) all << QJsonObject{{"number", i + 1}, {"text", QString("Sight %1 with a red tractor (pan 60, tilt -5)").arg(i + 1)}};
            return said(QJsonObject{{"pictures", all}});
        }
        return said(QJsonObject{{"answer", ""}, {"found", QJsonArray{QJsonObject{{"clip", 2}, {"time", 0.5}, {"start", 0.1}, {"end", second - 0.1}, {"pan", 60}, {"tilt", -5}, {"why", "A red tractor"}},
                                                                     QJsonObject{{"clip", 9}, {"time", 1}, {"start", 0}, {"end", 5}, {"pan", 0}, {"tilt", 0}, {"why", "Not there"}}}}});
    };
    const int unseen = search.pictures();
    check(search.ready() && unseen >= 2 && search.estimate() > 0, "clips to look at");
    search.find("tractor");
    check(search.looking(), "looks at them first");
    check(until([&] { return !search.running(); }) && !search.failed() && search.found().size() == 1, "finds it: " + search.message());
    check(claude.asked.size() == 2 && int(picturesOf(claude.asked[0]).size()) == unseen && picturesOf(claude.asked[1]).empty() && textsOf(claude.asked[1]).contains("red tractor"), "one question with pictures, one with words");
    check(until([&] { return !search.found()[0].toMap()["picture"].toString().isEmpty(); }), "with a picture of it");
    {
        const QImage shown = QImage::fromData(QByteArray::fromBase64(search.found()[0].toMap()["picture"].toString().section(',', 1).toLatin1()));
        check(shown.size() == QSize(320, 180), "of the right size");
    }
    check(search.pictures() == 0, "the clips are known now");
    search.find("tractor");
    check(until([&] { return !search.running(); }) && claude.asked.size() == 3, "so the next search is one question");
    {
        SceneSearch later(&ai, &project);
        check(later.pictures() == unseen, "known by this one");
        SceneSearch kept(&ai, &project);
        kept.keepIn(dir.filePath("described"));
        check(kept.pictures() == 0, "and by the next time the program runs");
    }
    search.show(0);
    check(project.previewing() && until([&] { return session.player.settled() && near(view.yaw(), 60, 0.1); }, 10000) && near(project.trimStart(), 0.1), "a result shows in its clip, with the view turned to it");
    const int sections = project.sectionCount();
    search.add(0);
    check(settled() && project.sectionCount() == sections + 1 && project.state().sections.back().track.still.yaw == 60 && near(project.state().sections.back().trimStart, 0.1), "and goes on the timeline that way");
    undo();
    claude.answer = [](const Asked&) { return said(QJsonObject{{"answer", "There is no castle."}, {"found", QJsonArray{}}}); };
    search.find("castle");
    check(until([&] { return !search.running(); }) && search.found().isEmpty() && search.message() == "There is no castle." && !search.failed(), "nothing found is no failure");

    // Titles, description, tags and chapters.
    Writer& writer = session.writer;
    project.backToTimeline();
    check(settled() && writer.ready() && writer.pictures() >= 6, "ready to write");
    Publish mine = project.state().publish;
    mine.title = "Mine";
    mine.description = "Old words\nMy bike: https://example.com/bike";
    mine.playlist = "Alps";
    project.setPublish(mine, {});
    claude.answer = [&](const Asked&) {
        return said(QJsonObject{{"titles", QJsonArray{"One <3", "Two", QString(200, 'x')}}, {"description", "We rode."}, {"tags", QJsonArray{"#alps", "motorbike", "Alps"}},
                                {"chapters", QJsonArray{QJsonObject{{"start", 0}, {"name", "Start"}}, QJsonObject{{"start", 1}, {"name", "Too soon"}}}}});
    };
    writer.write("Our trip");
    check(until([&] { return !writer.running(); }) && writer.written() && !writer.failed(), "written: " + writer.message());
    check(textsOf(claude.asked.back()).contains("Our trip") && textsOf(claude.asked.back()).contains("Old words") && int(picturesOf(claude.asked.back()).size()) == writer.pictures(), "from pictures of the video and what is there");
    check(writer.titles() == QStringList({"One 3", "Two"}) && writer.tags() == "alps, motorbike" && writer.chapters().isEmpty(), "only what YouTube takes: " + writer.titles().join('|') + ' ' + writer.tags());
    check(project.state().publish == mine, "nothing is changed yet");
    writer.use(1, true, false, true);
    check(project.state().publish.title == "Two" && project.state().publish.description == "We rode.\n\nMy bike: https://example.com/bike" && project.state().publish.tags.isEmpty() && project.state().publish.playlist == "Alps", "what was chosen is used, and links stay");
    undo();
    check(project.state().publish == mine, "as one change");
    QString spoken;
    QObject::connect(&writer, &Writer::spoken, [&](const QString& t) { spoken = t; });
    claude.answer = [](const Asked&) { return said(QJsonObject{{"text", "We left early."}}); };
    writer.writeSpeech("Calm");
    check(until([&] { return !spoken.isEmpty(); }) && spoken == "We left early.", "words for a voice");

    // The voice.
    FakeServer eleven;
    Voice& voice = session.voiceOver;
    voice.setServer(eleven.url());
    voice.setFolder(dir.filePath("voice"));
    eleven.answer = [](const Asked&) { return Reply{401, R"({"detail":{"status":"missing_permissions","message":"no"}})"}; };
    voice.useKey("xi-1");
    check(until([&] { return !voice.running(); }) && !voice.ready() && voice.failed() && voice.message().contains("Text to Speech"), "a key that may not: " + voice.message());
    QByteArray sound;
    {
        QFile f(QString::fromLocal8Bit(E360_SPEECH_SOUND));
        if (f.open(QIODevice::ReadOnly)) sound = f.readAll();
    }
    eleven.answer = [&](const Asked& a) {
        if (a.path == "/v1/voices") return Reply{200, R"({"voices":[{"voice_id":"a1","name":"Anna","labels":{"gender":"female","use_case":"social_media"},"preview_url":"https://x/y.mp3"},{"voice_id":"b2","name":"Ben","labels":{},"preview_url":"http://unsafe/"}]})"};
        return Reply{200, sound};
    };
    voice.useKey("xi-2");
    check(until([&] { return !voice.running(); }) && voice.ready() && voice.voices().size() == 2 && voice.voices()[0].toMap()["about"] == "female, social media" && voice.voices()[1].toMap()["sample"].toString().isEmpty() && ai.keys().read("elevenlabs") == "xi-2", "the voices");
    voice.setVoice(1);
    project.goTo(0.5);
    check(settled(), "at half a second");
    const double at = project.now();
    voice.speak("Hello: there / you?");
    check(until([&] { return !voice.running(); }) && !voice.failed() && project.state().music.size() == 1, "speaks: " + voice.message());
    if (!project.state().music.empty()) {
        const Music& m = project.state().music[0];
        check(near(m.start, at, 1e-6) && m.fadeOut == 0 && QFileInfo(m.file).fileName() == "Hello there you.mp3" && QFileInfo(m.file).size() == sound.size(), "where the playhead was: " + m.file);
        check(until([&] { return !project.musicPieces().empty(); }), "and can be heard");
    }
    check(eleven.asked.back().path == "/v1/text-to-speech/b2?output_format=mp3_44100_128" && eleven.asked.back().json()["text"] == "Hello: there / you?" && eleven.asked.back().headers["xi-api-key"] == "xi-2", "with the chosen voice");
    voice.speak("Hello: there / you?");
    check(until([&] { return !voice.running(); }) && project.state().music.size() == 2 && project.state().music[1].file.endsWith("you 2.mp3"), "a second one doesn't replace the first");
    eleven.answer = [](const Asked&) { return Reply{401, R"({"detail":{"status":"quota_exceeded","message":"no"}})"}; };
    voice.speak("More");
    check(until([&] { return !voice.running(); }) && voice.failed() && voice.message().contains("too few characters") && project.state().music.size() == 2, "a plan that is used up: " + voice.message());

    // Nothing of a key or an answer ends up in the project.
    check(project.saveCopy(dir.filePath("copy.360project")), "a copy");
    QFile saved(dir.filePath("copy.360project"));
    check(saved.open(QIODevice::ReadOnly) && !saved.readAll().contains("sk-right"), "no key in the project");

    // Another project has nothing to do with what was asked about this one.
    claude.answer = [](const Asked&) { return Reply{.silent = true}; };
    project.backToTimeline();
    check(settled() && writer.written(), "the details are still there");
    search.find("castle");
    check(search.running(), "still searching");
    const QString other = dir.filePath("other.osv");
    QFile::copy(QString::fromLocal8Bit(argv[1]), other);
    project.openAsVideo(QUrl::fromLocalFile(other));
    check(until([&] { return project.mediaCount() == 1 && project.state().media[0].clip.endsWith("other.osv"); }) && settled(), "another project");
    check(!search.running() && !writer.written() && edit.edits().isEmpty(), "starts without them");
    voice.forgetKey();
    ai.forgetKey();
    check(!ai.ready() && !voice.ready() && ai.keys().read("claude").isEmpty() && ai.keys().read("elevenlabs").isEmpty(), "keys can be forgotten");

    std::printf("%s\n", failures ? "FAILED" : "OK");
    return failures != 0;
}
