// The built-in help. Pages are the Markdown files in /help, compiled into the program; contents.txt puts them in order.
#pragma once

#include <QList>
#include <QObject>
#include <QVariantList>

namespace e360 {

class Help : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList pages READ pages CONSTANT)  // each {id, title, group}, in reading order
public:
    explicit Help(QObject* parent = nullptr);
    QVariantList pages() const;
    // A page in pieces, each {text, picture, about, anchor}: Markdown from one heading to the next, or a picture.
    Q_INVOKABLE QVariantList pieces(const QString& id) const;
    // What the release notes say about a version, as Markdown; about the newest when it isn't there.
    Q_INVOKABLE QString release(const QString& version) const;
    // The pages that have every word, best first: each {id, title, anchor, excerpt}.
    Q_INVOKABLE QVariantList search(const QString& words) const;

private:
    struct Piece { QString text, picture, about, anchor, heading, plain; };
    struct Page { QString id, title, group, also; QList<Piece> pieces; };
    static Page read(const QString& id, const QString& group);
    QList<Page> m_pages;
};

}  // namespace e360
