#pragma once

#include <QColor>
#include <QPointer>
#include <QQuickPaintedItem>
#include <QRectF>

#include "part.h"

// The curve of a temperature: how fast the fans turn at each one, in percent of
// their range, with a dot where it is now.
class Curve : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(Part *part READ part WRITE setPart NOTIFY partChanged)
    Q_PROPERTY(QColor color MEMBER m_color NOTIFY colorsChanged)
    Q_PROPERTY(QColor gridColor MEMBER m_gridColor NOTIFY colorsChanged)
    Q_PROPERTY(QColor textColor MEMBER m_textColor NOTIFY colorsChanged)
    Q_PROPERTY(QColor dotColor MEMBER m_dotColor NOTIFY colorsChanged)
    // Where the part's limits and 0 to 100% are, for what the window puts on it.
    Q_PROPERTY(QRectF plot READ plot NOTIFY plotChanged)

public:
    explicit Curve(QQuickItem *parent = nullptr);

    Part *part() const { return m_part; }
    void setPart(Part *part);
    QRectF plot() const;

    void paint(QPainter *painter) override;

signals:
    void partChanged();
    void colorsChanged();
    void plotChanged();

protected:
    void geometryChange(const QRectF &now, const QRectF &before) override;

private:
    QPointer<Part> m_part;
    QColor m_color;
    QColor m_gridColor;
    QColor m_textColor;
    QColor m_dotColor;
};
