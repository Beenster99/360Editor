// The projects opened or saved last, newest first. Kept with the program's own settings on this computer.
#pragma once

#include <QObject>
#include <QStringList>
#include <QVariantList>

namespace e360 {

class Recent : public QObject {
    Q_OBJECT
    // Each has: name, folder, url. One whose file is gone is left out, but comes back with its disk.
    Q_PROPERTY(QVariantList projects READ projects NOTIFY changed)

public:
    explicit Recent(QObject* parent = nullptr);
    QVariantList projects() const;
    void add(const QString& file);
    Q_INVOKABLE void clear();

signals:
    void changed();

private:
    void keep(const QStringList& files);
    QStringList m_files;
};

}  // namespace e360
