// What the media base shows: the clips, photos and sounds of the project in one list, as the person wants to see them. How it is
// sorted and drawn is remembered between runs. What it is narrowed down to is not, or footage would seem to be gone the next day.
#pragma once

#include <QDateTime>
#include <QHash>
#include <QObject>
#include <QSet>
#include <QString>
#include <QVariantList>

namespace e360 {

class Project;

class MediaShelf : public QObject {
    Q_OBJECT
    // What is in Project::media or Project::sounds, and for all: id (the file), kind ("video", "sphere", "photo", "sound" or
    // "broken"), index (in Project::media, or -1 for a sound), date (seconds since 1970, or 0).
    Q_PROPERTY(QVariantList items READ items NOTIFY changed)
    Q_PROPERTY(int count READ count NOTIFY changed)
    Q_PROPERTY(int total READ total NOTIFY changed)  // with those that are left out
    Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY changed)
    Q_PROPERTY(QString only READ only WRITE setOnly NOTIFY changed)  // see kOnly
    Q_PROPERTY(bool narrowed READ narrowed NOTIFY changed)
    Q_PROPERTY(QString order READ order WRITE setOrder NOTIFY changed)  // see kOrders
    Q_PROPERTY(bool backwards READ backwards WRITE setBackwards NOTIFY changed)
    Q_PROPERTY(QString look READ look WRITE setLook NOTIFY changed)  // see kLooks

public:
    static inline const QStringList kOnly{"all", "video", "sphere", "photo", "sound", "unused", "broken"};
    static inline const QStringList kOrders{"added", "name", "kind", "length", "date"};
    static inline const QStringList kLooks{"list", "small", "large"};

    explicit MediaShelf(Project* project, QObject* parent = nullptr);

    const QVariantList& items() const { return m_items; }
    int count() const { return int(m_items.size()); }
    int total() const { return m_total; }
    QString search() const { return m_search; }
    void setSearch(const QString& v);
    QString only() const { return m_only; }
    void setOnly(const QString& v);
    bool narrowed() const { return m_only != "all" || !m_search.trimmed().isEmpty(); }
    Q_INVOKABLE void showAll();
    QString order() const { return m_order; }
    void setOrder(const QString& v);
    bool backwards() const { return m_backwards; }
    void setBackwards(bool v);
    QString look() const { return m_look; }
    void setLook(const QString& v);

signals:
    void changed();

private:
    void renew();
    bool shows(const QVariantMap& item) const;
    double fileDate(const QString& file);

    Project* m_project;
    QVariantList m_items;
    int m_total = 0;
    QString m_search, m_only = "all", m_order = "added", m_look = "list";
    bool m_backwards = false, m_restarted = false;
    QSet<QString> m_known, m_new;  // files; the new ones have not been in sight yet
    QHash<QString, double> m_dates;
};

// Whether `a` comes before `b` for a person: clip 9 before clip 10, and capitals make no difference.
bool nameBefore(const QString& a, const QString& b);

}  // namespace e360
