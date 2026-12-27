// Keeps a copy of work that isn't saved, apart from the person's own file, and offers it after a crash or a power cut.
// The copy goes when the work is saved, or when the program is left in the ordinary way.
#pragma once

#include "project/Project.h"

#include <QLockFile>
#include <QTimer>
#include <memory>

namespace e360 {

class Recovery : public QObject {
    Q_OBJECT
    // What a run that ended badly left behind, the newest there is: its name, or empty when there is nothing.
    Q_PROPERTY(QString found READ found NOTIFY changed)
    Q_PROPERTY(QString foundWhen READ foundWhen NOTIFY changed)

public:
    explicit Recovery(Project* project, QObject* parent = nullptr);
    ~Recovery() override;

    // Begins looking after the project. Until then nothing is written, so runs without a person leave no trace.
    void start(const QString& folder, int delayMs = 5000);
    QString found() const;
    QString foundWhen() const;
    Q_INVOKABLE void open();    // carries on with it, still unsaved
    Q_INVOKABLE void forget();  // deletes it

signals:
    void changed();
    void failed();  // unsaved work can't be kept: said once

private:
    struct Copy {
        QString base;  // of its files: .360project, .from (the person's own file, if any) and .lock (someone is using it)
        std::unique_ptr<QLockFile> lock;
        QString work() const { return base + ".360project"; }
        QString from() const;
        void remove();
    };
    static std::unique_ptr<QLockFile> take(const QString& base);
    bool keep();  // false when there was no room

    Project* m_project;
    Copy m_mine;
    std::optional<Copy> m_found;
    QTimer m_soon;
    bool m_told = false;
};

}  // namespace e360
