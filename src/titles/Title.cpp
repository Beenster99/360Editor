#include "titles/Title.h"

#include <QFont>
#include <QMutexLocker>
#include <QPainter>
#include <QPen>
#include <QTextLayout>
#include <algorithm>
#include <cmath>

namespace e360 {
namespace {

// Titles are laid out in a picture whose shorter side is 1000, whatever is drawn, so lines always break in the same place.
constexpr double kShort = 1000, kWidest = 0.9;

struct Words {
    std::vector<std::unique_ptr<QTextLayout>> lines;  // one for each paragraph
    QSizeF size;
    double pixels = 0;
};

QSizeF paper(double aspect) { return aspect >= 1 ? QSizeF(kShort * aspect, kShort) : QSizeF(kShort, kShort / aspect); }

// How wide the outline is all round, as a part of the size of the letters.
constexpr double kOutline = 0.07;

// With `outline`, the letters are only that: black, and wider all round.
Words layOut(const Title& t, double aspect, bool outline = false) {
    Words w;
    w.pixels = std::max(1.0, t.size / 100 * kShort);
    QFont font;
    if (!t.font.isEmpty()) font.setFamily(t.font);
    font.setPixelSize(int(std::lround(w.pixels)));
    font.setBold(t.bold);
    font.setItalic(t.italic);
    font.setHintingPreference(QFont::PreferNoHinting);
    QTextOption option(t.align < 0 ? Qt::AlignLeft : t.align > 0 ? Qt::AlignRight : Qt::AlignHCenter);
    option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    const double widest = paper(aspect).width() * kWidest;
    double wide = 0, high = 0;
    for (const QString& text : t.text.split('\n')) {
        auto p = std::make_unique<QTextLayout>(text, font);
        p->setTextOption(option);
        if (outline) {
            QTextLayout::FormatRange all{0, int(text.size()), {}};
            all.format.setTextOutline(QPen(Qt::black, w.pixels * kOutline * 2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            all.format.setForeground(Qt::black);
            p->setFormats({all});
        }
        p->beginLayout();
        for (QTextLine line = p->createLine(); line.isValid(); line = p->createLine()) {
            line.setLineWidth(widest);
            line.setPosition({0, high});
            wide = std::max(wide, line.naturalTextWidth());
            high += line.height();
        }
        p->endLayout();
        w.lines.push_back(std::move(p));
    }
    // Now that the longest line is known, every line is set within that width.
    for (auto& p : w.lines)
        for (int i = 0; i < p->lineCount(); ++i) {
            const QTextLine line = p->lineAt(i);
            const double spare = wide - line.naturalTextWidth();
            // The layout put it inside `widest`; this is how far that is from where it should be.
            const double now = t.align < 0 ? 0 : t.align > 0 ? widest - line.naturalTextWidth() : (widest - line.naturalTextWidth()) / 2;
            const double want = t.align < 0 ? 0 : t.align > 0 ? spare : spare / 2;
            QTextLine(line).setPosition({want - now, line.y()});
        }
    w.size = {wide, high};
    return w;
}

// Room around the words, for the box or the shadow.
QSizeF margin(const Title& t, double pixels) {
    return t.back == TitleBack::Box ? QSizeF(pixels * 0.45, pixels * 0.22) : QSizeF(pixels * 0.25, pixels * 0.25);
}

// The mean of the pixels up to `r` away, along rows or down columns.
void soften(QImage& a, int r, bool down) {
    const int n = down ? a.height() : a.width(), rows = down ? a.width() : a.height();
    const qsizetype step = down ? a.bytesPerLine() : 1, next = down ? 1 : a.bytesPerLine();
    std::vector<uchar> line(static_cast<size_t>(n));
    for (int row = 0; row < rows; ++row) {
        uchar* p = a.bits() + row * next;
        for (int i = 0; i < n; ++i) line[size_t(i)] = p[i * step];
        const auto at = [&](int i) { return i < 0 || i >= n ? 0 : int(line[size_t(i)]); };
        int sum = 0;
        for (int i = -r; i <= r; ++i) sum += at(i);
        for (int i = 0; i < n; ++i) {
            p[i * step] = uchar(sum / (2 * r + 1));
            sum += at(i + r + 1) - at(i - r);
        }
    }
}

QImage shadowOf(const QImage& words, int radius) {
    QImage a = words.convertToFormat(QImage::Format_Alpha8);
    for (int i = 0; i < 2; ++i) {
        soften(a, radius, false);
        soften(a, radius, true);
    }
    QImage out(a.size(), QImage::Format_RGBA8888_Premultiplied);
    for (int y = 0; y < a.height(); ++y) {
        const uchar* from = a.constScanLine(y);
        uchar* to = out.scanLine(y);
        for (int x = 0; x < a.width(); ++x) {
            to[x * 4] = to[x * 4 + 1] = to[x * 4 + 2] = 0;
            to[x * 4 + 3] = uchar(std::min(230, from[x] * 3 / 2));
        }
    }
    return out;
}

}  // namespace

QRectF titleBox(const Title& t, double aspect) {
    const Words w = layOut(t, aspect);
    const QSizeF room = margin(t, w.pixels), page = paper(aspect);
    const double wide = (w.size.width() + 2 * room.width()) / page.width(), high = (w.size.height() + 2 * room.height()) / page.height();
    return {t.x - wide * (t.align + 1) / 2, t.y - high / 2, wide, high};
}

QVariantMap titleLooks(const Title& t, double aspect) {
    return {{"text", t.text}, {"font", t.font}, {"size", t.size}, {"bold", t.bold}, {"italic", t.italic}, {"color", t.color}, {"align", t.align},
            {"back", int(t.back)}, {"x", t.x}, {"y", t.y}, {"box", titleBox(t, aspect)}};
}

void setTitleLooks(Title& t, const QVariantMap& v, double aspect) {
    const auto number = [&](const char* name, double was, double low, double high) { return std::clamp(v.value(name, was).toDouble(), low, high); };
    t.size = number("size", t.size, 1, 50);
    t.x = number("x", t.x, 0, 1);
    t.y = number("y", t.y, 0, 1);
    // Setting its lines another way leaves the title where it is.
    const QRectF box = titleBox(t, aspect);
    const int align = t.align;
    t.align = std::clamp(v.value("align", t.align).toInt(), -1, 1);
    if (t.align != align && !v.contains("x")) t.x = std::clamp(box.left() + box.width() * (t.align + 1) / 2, 0.0, 1.0);
    t.back = TitleBack(std::clamp(v.value("back", int(t.back)).toInt(), 0, kTitleBackCount - 1));
    t.text = v.value("text", t.text).toString();
    t.font = v.value("font", t.font).toString();
    t.bold = v.value("bold", t.bold).toBool();
    t.italic = v.value("italic", t.italic).toBool();
    if (const auto c = v.value("color", t.color).value<QColor>(); c.isValid()) t.color = c;
}

double titleStrength(const Title& t, double now) {
    // A picture belongs to the title when it begins inside it. Times of pictures are rounded.
    const double since = now - t.start + 1e-4, left = t.end() - now - 1e-4;
    if (since < 0 || left <= 0) return 0;
    for (const auto& [from, to] : t.covered)
        if (now + 1e-4 >= from && now + 1e-4 < to) return 0;
    const double fade = std::min(t.fade, t.seconds / 2);
    return fade <= 0 ? 1 : std::clamp(std::min(since, left) / fade, 0.0, 1.0);
}

Overlay drawTitle(const Title& t, QSize picture) {
    if (picture.isEmpty() || t.text.trimmed().isEmpty()) return {};
    const double aspect = double(picture.width()) / picture.height(), scale = std::min(picture.width(), picture.height()) / kShort;
    const Words w = layOut(t, aspect);
    const QSizeF room = margin(t, w.pixels);
    const QSizeF whole((w.size.width() + 2 * room.width()) * scale, (w.size.height() + 2 * room.height()) * scale);
    // Whole pixels, so that nothing is resampled where it is drawn at its own size.
    const QSize size(int(std::ceil(whole.width())), int(std::ceil(whole.height())));
    const int left = int(std::lround(t.x * picture.width() - size.width() * (t.align + 1) / 2.0)), top = int(std::lround(t.y * picture.height() - size.height() / 2.0));
    QImage words(size, QImage::Format_RGBA8888_Premultiplied);
    if (words.isNull()) return {};
    words.fill(Qt::transparent);
    {
        QPainter p(&words);
        p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
        p.scale(scale, scale);
        p.setPen(t.color);
        for (const auto& line : w.lines) line->draw(&p, {room.width(), room.height()});
    }
    if (t.back != TitleBack::None) {
        QImage under(size, QImage::Format_RGBA8888_Premultiplied);
        under.fill(Qt::transparent);
        QPainter p(&under);
        p.setRenderHint(QPainter::Antialiasing);
        if (t.back == TitleBack::Box) {
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(0, 0, 0, 160));
            const double round = w.pixels * scale * 0.15;
            p.drawRoundedRect(QRectF(QPointF(0, 0), QSizeF(size)), round, round);
        } else if (t.back == TitleBack::Outline) {
            p.save();
            p.scale(scale, scale);
            const Words round = layOut(t, aspect, true);
            for (const auto& line : round.lines) line->draw(&p, {room.width(), room.height()});
            p.restore();
        } else {
            const double drop = w.pixels * scale * 0.03;
            p.drawImage(QPointF(drop, drop), shadowOf(words, std::max(1, int(std::lround(w.pixels * scale * 0.05)))));
        }
        p.drawImage(0, 0, words);
        p.end();
        words = std::move(under);
    }
    return {std::make_shared<const QImage>(std::move(words)),
            {double(left) / picture.width(), double(top) / picture.height(), double(size.width()) / picture.width(), double(size.height()) / picture.height()}, 1};
}

std::vector<Overlay> TitleSet::at(double seconds, QSize picture, int solid) const {
    std::vector<Overlay> out;
    const QMutexLocker lock(&m_mutex);
    if (m_size != picture) {
        m_size = picture;
        m_drawn.clear();
    }
    m_drawn.resize(m_titles.size());
    for (size_t i = 0; i < m_titles.size(); ++i) {
        const double strength = titleStrength(m_titles[i], seconds);
        if (strength <= 0) {
            // Captions come by the hundreds, so those that are over are not kept.
            if (seconds < m_titles[i].start - 1 || seconds > m_titles[i].end() + 1) m_drawn[i] = {};
            continue;
        }
        if (!m_drawn[i].image) m_drawn[i] = drawTitle(m_titles[i], picture);
        if (!m_drawn[i].image) continue;
        out.push_back(m_drawn[i]);
        out.back().strength = int(i) == solid ? 1 : strength;
    }
    return out;
}

}  // namespace e360
