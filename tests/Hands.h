// Uses a window the way a person does: finds things by the words on them, and clicks and drags with the mouse.
#pragma once

#include <QQuickItem>
#include <QQuickWindow>
#include <QTest>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

static int failures = 0;
static void check(bool ok, const QString& what) {
    if (ok) return;
    ++failures;
    std::printf("FAIL %s\n", qPrintable(what));
}

static QStringList complaints;
static QtMessageHandler before;
static void listen(QtMsgType type, const QMessageLogContext& context, const QString& text) {
    if (type != QtDebugMsg && text.contains("qrc:/ui")) complaints << text;
    before(type, context, text);
}

static QQuickWindow* window;

// The first item in sight whose words or tooltip are these.
static QQuickItem* find(QQuickItem* in, const QString& words) {
    if (!in->isVisible()) return nullptr;
    if (in->property("text").toString() == words || in->property("tip").toString() == words || in->property("label").toString() == words)
        return in;
    for (auto* child : in->childItems())
        if (auto* found = find(child, words)) return found;
    return nullptr;
}
static QQuickItem* find(const QString& words) { return find(window->contentItem()->parentItem() ? window->contentItem()->parentItem() : window->contentItem(), words); }
// Stops here rather than crash later, when something the next steps need is missing.
static QQuickItem* need(const QString& words) {
    QQuickItem* item = nullptr;
    if (QTest::qWaitFor([&] { return (item = find(words)) != nullptr; }, 15000)) return item;  // a busy computer can take long
    std::printf("FAIL \"%s\" is on screen, in a window of %d x %d\nFAILED\n", qPrintable(words), window->width(), window->height());
    std::exit(1);
}
static QPoint middle(QQuickItem* item) { return item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint(); }

// Scrolls the settings down to something that a small window doesn't show at first.
static void reveal(const QString& words) {
    QQuickItem* item = need(words);
    for (QQuickItem* i = item->parentItem(); i; i = i->parentItem())
        if (i->inherits("QQuickFlickable")) {
            const double most = std::max(0.0, i->property("contentHeight").toDouble() - i->height());
            const double off = item->mapToItem(i, QPointF(0, item->height() / 2)).y() - i->height() / 2;
            i->setProperty("contentY", std::clamp(i->property("contentY").toDouble() + off, 0.0, most));
            QTest::qWait(60);
            return;
        }
}

// Whether a small window shows the middle of it, and not only by a hair: fonts differ a little between computers.
static bool inSight(QQuickItem* item) {
    for (QQuickItem* i = item->parentItem(); i; i = i->parentItem())
        if (i->inherits("QQuickFlickable") && i->property("contentHeight").toDouble() > i->height()) {
            const double y = item->mapToItem(i, QPointF(0, item->height() / 2)).y();
            return y > 8 && y < i->height() - 8;
        }
    return true;
}

static void click(const QString& words) {
    QQuickItem* item = nullptr;
    check(QTest::qWaitFor([&] { return (item = find(words)) != nullptr; }, 15000), "\"" + words + "\" is on screen");
    if (!item) return;
    if (!inSight(item)) reveal(words);
    check(item->isEnabled(), "\"" + words + "\" can be used");
    QTest::mouseMove(window, middle(item));
    QTest::mouseClick(window, Qt::LeftButton, {}, middle(item));
    QTest::qWait(60);
}
// From a menu that is open, which can lie over a button with the same words.
static void choose(const QString& words) {
    QQuickItem* over = nullptr;
    for (auto* child : window->contentItem()->parentItem() ? window->contentItem()->parentItem()->childItems() : window->contentItem()->childItems())
        if (child->inherits("QQuickOverlay")) over = child;
    QQuickItem* item = nullptr;
    check(over && QTest::qWaitFor([&] { return (item = find(over, words)) != nullptr; }, 5000), "the menu has \"" + words + "\"");
    if (!item) return;
    QTest::mouseMove(window, middle(item));
    QTest::mouseClick(window, Qt::LeftButton, {}, middle(item));
    QTest::qWait(60);
}
// The one furthest to the right of several with the same words, such as the tab Effects of the inspector.
[[maybe_unused]] static void findAll(QQuickItem* in, const QString& words, QList<QQuickItem*>& out) {
    if (!in->isVisible()) return;
    if (in->property("text").toString() == words) out << in;
    for (auto* child : in->childItems()) findAll(child, words, out);
}
[[maybe_unused]] static void clickRight(const QString& words) {
    need(words);
    QList<QQuickItem*> all;
    findAll(window->contentItem(), words, all);
    check(!all.isEmpty(), "\"" + words + "\" is on screen");
    if (all.isEmpty()) return;
    QTest::mouseClick(window, Qt::LeftButton, {}, middle(*std::max_element(all.begin(), all.end(), [](QQuickItem* a, QQuickItem* b) { return middle(a).x() < middle(b).x(); })));
    QTest::qWait(60);
}
static void rightClick(const QString& words) {
    QTest::mouseClick(window, Qt::RightButton, {}, middle(need(words)));
    QTest::qWait(150);
}
static void drag(QPoint from, QPoint to) {
    QTest::mousePress(window, Qt::LeftButton, {}, from);
    for (int i = 1; i <= 5; ++i) QTest::mouseMove(window, from + (to - from) * i / 5, 15);
    QTest::mouseRelease(window, Qt::LeftButton, {}, to);
    QTest::qWait(60);
}
