// What this computer has, and how much of it the program is using now.
#pragma once

#include <QObject>
#include <QVariantMap>

namespace e360 {

class Machine : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    // Has: system, memory (in the computer), used (by this program), and card, cardMemory, cardUsed for the graphics card that
    // Windows gives to programs first. Megabytes. What can't be told is empty or 0.
    Q_INVOKABLE QVariantMap look() const;
};

}  // namespace e360
