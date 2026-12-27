// Shows a QImage in the window.
#pragma once

#include <QImage>
#include <QPainter>
#include <QQuickPaintedItem>

namespace e360 {

class PictureItem : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(QImage picture READ picture WRITE setPicture NOTIFY pictureChanged)

public:
    explicit PictureItem(QQuickItem* parent = nullptr) : QQuickPaintedItem(parent) {}
    QImage picture() const { return m_picture; }
    void setPicture(const QImage& p) {
        if (p.cacheKey() == m_picture.cacheKey()) return;
        m_picture = p;
        emit pictureChanged();
        update();
    }
    void paint(QPainter* painter) override {
        if (m_picture.isNull()) return;
        // Scaled down well at once: the painter alone skips pixels when the picture is much larger.
        const qreal dots = painter->device()->devicePixelRatioF();
        const QSize size = (boundingRect().size() * dots).toSize();
        QImage p = m_picture.width() > size.width() * 3 / 2 ? m_picture.scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation) : m_picture;
        painter->setRenderHint(QPainter::SmoothPixmapTransform);
        painter->drawImage(boundingRect(), p);
    }

signals:
    void pictureChanged();

private:
    QImage m_picture;
};

}  // namespace e360
