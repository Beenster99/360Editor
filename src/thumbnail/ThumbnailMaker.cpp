#include "thumbnail/ThumbnailMaker.h"

#include <QBuffer>
#include <QDir>
#include <QFileInfo>
#include <QImageWriter>
#include <QOffscreenSurface>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <algorithm>
#include <cmath>

namespace e360 {
namespace {

constexpr int kSuggestions = 8, kMostLooks = 48;
constexpr const char* kStylesKey = "thumbnail/styles";

Title words(const QString& text, double size, double x, double y, int align, QColor color, TitleBack back) {
    Title t;
    t.text = text;
    t.size = size;
    t.x = x;
    t.y = y;
    t.align = align;
    t.color = color;
    t.back = back;
    return t;
}

// As a file of this kind, by its name's ending. Empty with `error` set if that fails.
QByteArray encoded(const QImage& picture, const QString& file, QString& error) {
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    const bool png = file.endsWith(".png", Qt::CaseInsensitive);
    QImageWriter writer(&buffer, png ? "png" : "jpg");
    if (!png) {
        writer.setQuality(94);
        writer.setOptimizedWrite(true);
    }
    if (writer.write(picture)) return bytes;
    error = writer.errorString();
    return {};
}

}  // namespace

ThumbnailMaker::ThumbnailMaker(Project* project, QObject* parent) : QObject(parent), m_project(project) {
#ifndef Q_OS_WIN
    m_surface = std::make_unique<QOffscreenSurface>();
    m_surface->create();
#endif
    connect(project, &Project::changed, this, [this] { if (m_active) refresh(); });
    m_thread = std::thread([this] { run(); });
}

ThumbnailMaker::~ThumbnailMaker() {
    {
        std::lock_guard lock(m_mutex);
        m_quit = true;
    }
    m_wake.notify_all();
    m_thread.join();
}

// ---- What it is now

const Thumbnail& ThumbnailMaker::now() const {
    const auto& kept = m_project->state().thumbnail;
    return kept && sectionOf(*kept) >= 0 ? *kept : m_draft;
}

int ThumbnailMaker::sectionOf(const Thumbnail& t) const {
    for (int i = 0; i < m_project->sectionCount(); ++i) {
        const Section& s = m_project->state().sections[size_t(i)];
        if (s.clip == t.clip && t.time >= s.trimStart - 1e-3 && t.time <= m_project->endOfSection(i) + 1e-3) return i;
    }
    return -1;
}

std::pair<int, double> ThumbnailMaker::place(double seconds) const {
    const auto& shots = m_project->shots();
    const size_t count = shots.size();
    if (!count) return {-1, 0};
    size_t i = 0;
    while (i + 1 < count && shots[i + 1].start <= seconds + 1e-6) ++i;
    // Empty space makes no thumbnail, so take the start of what follows it. There is always something.
    while (i + 1 < count && isEmpty(shots[i].section)) seconds = shots[++i].start;
    while (i > 0 && isEmpty(shots[i].section)) seconds = shots[i--].start;
    const Section& s = shots[i].section;
    const double end = shots[i].end;
    const Pace pace = s.speed.plain() ? Pace() : Pace(s.trimStart, end, s.speed);
    return {shots[i].source, std::clamp(pace.clip(s.trimStart + seconds - shots[i].start), s.trimStart, std::max(s.trimStart, end))};
}

CameraPose ThumbnailMaker::videoView(int section, double clipTime) const {
    if (section < 0) return {};
    const SectionJob job = m_project->job(section);
    const CameraPose pose = job.camera(clipTime);
    return tidyPose(m_framing && m_project->facts(job.section.clip).is360 ? framed(pose, m_framing(job.section.settings)) : pose);
}

double ThumbnailMaker::time() const {
    const int i = sectionOf(now());
    return i < 0 ? 0 : m_project->onTimelineOf(i, now().time);
}

bool ThumbnailMaker::canTurn() const { return m_project->facts(now().clip).is360; }

bool ThumbnailMaker::turned() const { return canTurn() && !(now().pose == videoView(sectionOf(now()), now().time)); }

QVariantList ThumbnailMaker::words() const {
    QVariantList out;
    for (const Title& t : now().words) out << titleLooks(t, kAspect);
    return out;
}

double ThumbnailMaker::effect(const QString& name) const {
    for (size_t i = 0; i < size_t(kEffectCount); ++i)
        if (name == QLatin1String(kEffectNames[i])) return now().effects.amount[i];
    return 0;
}

// ---- Changing it

void ThumbnailMaker::edit(const QString& name, const std::function<void(Thumbnail&)>& change) {
    Thumbnail t = now();
    change(t);
    if (t == now()) return;
    m_project->setThumbnail(name, t);
}

void ThumbnailMaker::setTime(double seconds) {
    const auto [section, at] = place(seconds);
    if (section < 0) return;
    const bool follows = !turned();
    const QString clip = m_project->state().sections[size_t(section)].clip;
    edit("time", [&](Thumbnail& t) {
        t.clip = clip;
        t.time = at;
        // An angle the person chose stays while they look for the best moment.
        if (follows) t.pose = videoView(section, at);
    });
}

void ThumbnailMaker::step(int frames) {
    const int i = sectionOf(now());
    if (i < 0) return;
    const double fps = m_project->facts(now().clip).fps;
    setTime(std::clamp(m_project->onTimelineOf(i, now().time + frames / (fps > 0 ? fps : 30)), 0.0, m_project->timelineLength()));
}

void ThumbnailMaker::turn(double dx, double dy) {
    if (canTurn()) edit("turn", [&](Thumbnail& t) { t.pose = dragPose(t.pose, dx, dy); });
}

void ThumbnailMaker::zoom(double factor) {
    if (!canTurn()) return;
    edit("zoom", [&](Thumbnail& t) {
        t.pose.fov *= factor;
        t.pose = tidyPose(t.pose);
    });
}

void ThumbnailMaker::resetView() {
    edit({}, [&](Thumbnail& t) { t.pose = videoView(sectionOf(t), t.time); });
}

void ThumbnailMaker::setChosen(int index) {
    index = index < 0 || index >= int(now().words.size()) ? -1 : index;
    if (index == m_chosen) return;
    m_chosen = index;
    emit changed();
}

void ThumbnailMaker::addWords() {
    // Below what is there, in the same looks.
    Title t = now().words.empty() ? e360::words({}, 17, 0.05, 0.78, -1, Qt::white, TitleBack::Outline) : now().words.back();
    t.text = tr("YOUR WORDS");
    if (!now().words.empty()) t.y = t.y > 0.6 ? t.y - 0.25 : t.y + 0.25;
    m_chosen = int(now().words.size());
    edit("add", [&](Thumbnail& n) { n.words.push_back(t); });
}

void ThumbnailMaker::removeWords(int index) {
    if (index < 0 || index >= int(now().words.size())) return;
    m_chosen = -1;
    edit("remove", [&](Thumbnail& t) { t.words.erase(t.words.begin() + index); });
}

void ThumbnailMaker::setWords(int index, const QVariantMap& values) {
    if (index < 0 || index >= int(now().words.size())) return;
    edit(QString("words %1 %2").arg(index).arg(values.keys().join(' ')), [&](Thumbnail& t) { setTitleLooks(t.words[size_t(index)], values, kAspect); });
}

void ThumbnailMaker::setPop(double v) {
    edit("pop", [&](Thumbnail& t) { t.pop = std::clamp(v, 0.0, 1.0); });
}

void ThumbnailMaker::setEffect(const QString& name, double amount) {
    for (size_t i = 0; i < size_t(kEffectCount); ++i)
        if (name == QLatin1String(kEffectNames[i])) edit(name, [&](Thumbnail& t) { t.effects.amount[i] = std::clamp(amount, 0.0, 1.0); });
}

// ---- Styles

std::vector<ThumbnailMaker::Style> ThumbnailMaker::builtInStyles() {
    const QString yours = tr("YOUR WORDS");
    const auto with = [](double sharpen, double vignette, double glow) {
        EffectSettings e;
        e.amount[size_t(Effect::Sharpen)] = sharpen;
        e.amount[size_t(Effect::Vignette)] = vignette;
        e.amount[size_t(Effect::Glow)] = glow;
        return e;
    };
    return {{tr("Bold"), {e360::words(yours, 19, 0.05, 0.8, -1, Qt::white, TitleBack::Outline)}, with(0.3, 0.25, 0), 0.5},
            {tr("Adventure"),
             {e360::words(yours, 22, 0.5, 0.42, 0, QColor("#ffd24a"), TitleBack::Outline), e360::words(tr("AND A SECOND LINE"), 10, 0.5, 0.64, 0, Qt::white, TitleBack::Box)},
             with(0.3, 0.5, 0), 0.6},
            {tr("Clean"), {e360::words(yours, 12, 0.05, 0.86, -1, Qt::white, TitleBack::Shadow)}, with(0.2, 0, 0), 0.25}};
}

std::vector<ThumbnailMaker::Style> ThumbnailMaker::allStyles() const {
    auto out = builtInStyles();
    for (const QVariant& v : QSettings().value(kStylesKey).toList()) {
        const QVariantMap m = v.toMap();
        Style s{m["name"].toString(), {}, {}, std::clamp(m["pop"].toDouble(), 0.0, 1.0), true};
        for (const QVariant& w : m["words"].toList()) {
            Title t;
            setTitleLooks(t, w.toMap(), kAspect);
            s.words.push_back(t);
        }
        for (size_t i = 0; i < s.effects.amount.size(); ++i) s.effects.amount[i] = std::clamp(m["effects"].toMap()[QLatin1String(kEffectNames[i])].toDouble(), 0.0, 1.0);
        if (!s.name.isEmpty()) out.push_back(std::move(s));
    }
    return out;
}

void ThumbnailMaker::storeStyles(const std::vector<Style>& styles) {
    QVariantList list;
    for (const Style& s : styles) {
        if (!s.own) continue;
        QVariantList words;
        for (const Title& t : s.words) {
            QVariantMap looks = titleLooks(t, kAspect);
            looks.remove("box");
            words << looks;
        }
        QVariantMap effects;
        for (size_t i = 0; i < s.effects.amount.size(); ++i) effects[QLatin1String(kEffectNames[i])] = s.effects.amount[i];
        list << QVariantMap{{"name", s.name}, {"words", words}, {"effects", effects}, {"pop", s.pop}};
    }
    QSettings().setValue(kStylesKey, list);
    emit stylesChanged();
}

QVariantList ThumbnailMaker::styles() const {
    QVariantList out;
    for (const Style& s : allStyles()) out << QVariantMap{{"name", s.name}, {"own", s.own}};
    return out;
}

void ThumbnailMaker::useStyle(int index) {
    const auto all = allStyles();
    if (index < 0 || index >= int(all.size())) return;
    const Style& s = all[size_t(index)];
    edit({}, [&](Thumbnail& t) {
        // The person's own words move into the new looks. Any the style has no place for keep theirs.
        const auto mine = std::exchange(t.words, s.words);
        for (size_t i = 0; i < mine.size(); ++i) {
            if (i < t.words.size()) t.words[i].text = mine[i].text;
            else t.words.push_back(mine[i]);
        }
        t.effects = s.effects;
        t.pop = s.pop;
    });
    if (m_chosen < 0) setChosen(0);
}

void ThumbnailMaker::saveStyle(const QString& name) {
    const QString called = name.trimmed();
    if (called.isEmpty()) return;
    auto all = allStyles();
    std::erase_if(all, [&](const Style& s) { return s.own && s.name.compare(called, Qt::CaseInsensitive) == 0; });
    all.push_back({called, now().words, now().effects, now().pop, true});
    storeStyles(all);
}

void ThumbnailMaker::removeStyle(int index) {
    auto all = allStyles();
    if (index < 0 || index >= int(all.size()) || !all[size_t(index)].own) return;
    all.erase(all.begin() + index);
    storeStyles(all);
}

// ---- Drawing it

void ThumbnailMaker::wake(bool search) {
    if (m_active || m_project->sectionCount() == 0) return;
    m_active = true;
    const auto& kept = m_project->state().thumbnail;
    m_draft = kept ? *kept : Thumbnail{};
    if (!kept || sectionOf(*kept) < 0) {
        // Its moment is no longer in the video, or there was none yet. Begin where the playhead is.
        const auto [section, at] = place(m_project->previewing() ? 0 : m_project->now());
        m_draft.clip = m_project->state().sections[size_t(section)].clip;
        m_draft.time = at;
        m_draft.pose = videoView(section, at);
    }
    m_chosen = m_draft.words.empty() ? -1 : 0;
    m_saved.clear();
    m_saveProblem.clear();
    emit savedChanged();
    {
        std::lock_guard lock(m_mutex);
        m_awake = true;
    }
    refresh();
    if (search) look();
}

void ThumbnailMaker::sleep() {
    if (!m_active) return;
    m_active = false;
    {
        std::lock_guard lock(m_mutex);
        m_awake = false;
        m_toShow.reset();
        m_toLook.clear();
        ++m_search;
    }
    m_wake.notify_all();
    emit changed();
}

std::optional<Still> ThumbnailMaker::finished() const {
    const auto& kept = m_project->state().thumbnail;
    if (!kept || sectionOf(*kept) < 0) return {};
    return still(kSaved);
}

QString ThumbnailMaker::write(StillPainter& painter, Still& still, const QString& file) {
    std::string why;
    const QImage image = painter.draw(still, why);
    painter.forget(still.size);
    if (image.isNull()) return QString::fromStdString(why);
    QString problem;
    const QByteArray bytes = encoded(image, file, problem);
    if (bytes.isEmpty()) return problem;
    QSaveFile out(file);
    if (!(out.open(QIODevice::WriteOnly) && out.write(bytes) == bytes.size() && out.commit())) return tr("The picture could not be saved: %1").arg(out.errorString());
    if (bytes.size() > kLargestFile) return tr("This file is larger than the 50 MB that YouTube takes. Save it as a .jpg instead.");
    return {};
}

Still ThumbnailMaker::still(QSize size) const {
    const Thumbnail& t = now();
    const int section = sectionOf(t);
    Still s;
    s.part = m_part(section, t.pop);
    const double noise = s.part.effects.noise;  // the clip's, not a matter of style
    s.part.effects = t.effects;
    s.part.effects.noise = noise;
    s.time = std::min(t.time, std::max(s.part.start, s.part.end - 0.5 / std::max(1.0, m_project->facts(t.clip).fps)));
    s.pose = t.pose;
    s.words = t.words;
    s.size = size;
    return s;
}

void ThumbnailMaker::refresh() {
    if (m_project->sectionCount() == 0) return sleep();
    if (sectionOf(now()) < 0) {  // an undo took its section away
        const auto [section, at] = place(0);
        m_draft.clip = m_project->state().sections[size_t(section)].clip;
        m_draft.time = at;
        m_draft.pose = videoView(section, at);
    }
    if (m_chosen >= int(now().words.size())) m_chosen = -1;
    ++m_version;
    if (!m_saving && !m_saved.isEmpty()) {
        m_saved.clear();
        emit savedChanged();
    }
    {
        std::lock_guard lock(m_mutex);
        m_toShow = Order{still(kShown), {}};
    }
    m_wake.notify_all();
    emit changed();
}

void ThumbnailMaker::look() {
    m_suggestions.clear();
    m_looks.clear();
    m_moments.clear();
    m_small.clear();
    m_searched = 0;
    const double whole = m_project->timelineLength();
    const int count = std::clamp(int(whole), 1, kMostLooks);
    std::deque<Look> list;
    std::map<int, ExportPart> parts;
    for (int i = 0; i < count; ++i) {
        const auto [section, at] = place(whole * (i + 0.5) / count);
        if (section < 0) continue;
        if (!parts.contains(section)) parts[section] = m_part(section, 0);
        const ExportPart& p = parts[section];
        Look l;
        l.still.part = p;
        l.still.part.effects = {};
        l.still.time = at;
        l.still.pose = videoView(section, at);
        l.still.size = kSmall;
        l.still.rough = true;
        l.start = p.start;
        l.end = p.end;
        l.speed = p.speed;
        l.at = m_project->startOfSection(section);
        list.push_back(std::move(l));
    }
    {
        std::lock_guard lock(m_mutex);
        ++m_search;
        m_toLook = std::move(list);
    }
    m_wake.notify_all();
    emit suggestionsChanged();
}

QUrl ThumbnailMaker::suggestedFile() const {
    QString folder = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    if (folder.isEmpty() || !QDir(folder).exists()) folder = QDir::homePath();
    const QString name = m_project->name().isEmpty() ? QFileInfo(now().clip).completeBaseName() : m_project->name();
    const QString base = folder + '/' + name + tr(" thumbnail");
    QString file = base + ".jpg";
    for (int i = 2; QFileInfo::exists(file); ++i) file = QStringLiteral("%1 %2.jpg").arg(base).arg(i);
    return QUrl::fromLocalFile(file);
}

void ThumbnailMaker::save(const QUrl& url) {
    if (!m_active || m_saving) return;
    QString file = url.toLocalFile();
    if (!file.endsWith(".jpg", Qt::CaseInsensitive) && !file.endsWith(".jpeg", Qt::CaseInsensitive) && !file.endsWith(".png", Qt::CaseInsensitive)) file += ".jpg";
    m_saving = true;
    m_saved.clear();
    m_saveProblem.clear();
    {
        std::lock_guard lock(m_mutex);
        m_toSave = Order{still(kSaved), file};
    }
    m_wake.notify_all();
    emit savedChanged();
}

void ThumbnailMaker::run() {
    std::optional<StillPainter> painter;
    std::unique_lock lock(m_mutex);
    for (;;) {
        // A picture being saved is finished, also when the window has been closed.
        m_wake.wait(lock, [&] { return m_quit || m_toSave || (m_awake ? m_toShow || !m_toLook.empty() : painter.has_value()); });
        if (m_quit) return;
        if (!m_awake && !m_toSave) {
            lock.unlock();
            painter.reset();
            lock.lock();
            continue;
        }
        if (!painter) painter.emplace(m_surface.get());
        std::string why;
        if (m_toSave) {
            Order order = *std::exchange(m_toSave, std::nullopt);
            lock.unlock();
            const QString problem = write(*painter, order.still, order.file);
            give([this, problem, file = order.file] {
                m_saving = false;
                m_saveProblem = problem;
                if (problem.isEmpty()) m_saved = QUrl::fromLocalFile(file);
                emit savedChanged();
            });
        } else if (m_toShow) {
            Order order = *std::exchange(m_toShow, std::nullopt);
            lock.unlock();
            const QImage image = painter->draw(order.still, why);
            give([this, image, problem = QString::fromStdString(why)] {
                if (!m_active) return;
                if (!image.isNull()) m_picture = image;
                m_error = problem;
                emit pictureChanged();
            });
        } else {
            Look l = std::move(m_toLook.front());
            m_toLook.pop_front();
            const int search = m_search, left = int(m_toLook.size());
            lock.unlock();
            const QImage image = painter->draw(l.still, why);
            const FrameLooks looks = looksOf(image);
            const Pace pace = l.speed.plain() ? Pace() : Pace(l.start, l.end, l.speed);
            const double at = l.at + std::max(0.0, pace.watched(std::max(l.start, l.still.time)) - l.start);
            give([this, image, looks, at, search, left] {
                if (search != m_search) return;
                if (!image.isNull()) {
                    m_looks.push_back(looks);
                    m_moments.push_back(at);
                    m_small.push_back(image);
                }
                m_searched = left ? double(m_moments.size()) / double(m_moments.size() + size_t(left)) : 1;
                if (!left) {
                    const double whole = m_project->timelineLength();
                    m_suggestions.clear();
                    for (size_t i : bestFrames(m_looks, m_moments, kSuggestions, std::min(whole / 12, 10.0)))
                        m_suggestions << QVariantMap{{"time", m_moments[i]}, {"picture", m_small[i]}};
                    m_small.clear();
                }
                emit suggestionsChanged();
            });
        }
        lock.lock();
    }
}

}  // namespace e360
