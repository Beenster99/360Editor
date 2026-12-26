// The built-in help. Pages are the Markdown files in /help, compiled into the program.
#pragma once

#include <QObject>
#include <QVariantList>

namespace e360 {

class Help : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList pages READ pages CONSTANT)  // each {id, title}, in reading order
public:
    explicit Help(QObject* parent = nullptr);
    QVariantList pages() const { return m_pages; }
    Q_INVOKABLE QString text(const QString& id) const;
    // Ids of the pages that contain every word of `words`.
    Q_INVOKABLE QStringList search(const QString& words) const;

private:
    QVariantList m_pages;
};

}  // namespace e360
