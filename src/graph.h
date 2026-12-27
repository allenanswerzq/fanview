#pragma once

#include <QColor>
#include <QPointer>
#include <QQuickPaintedItem>

#include "part.h"

// The last minutes of a part: RPM from 0 up, or °C with a line at both ends of
// its range.
class Graph : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(Part *part READ part WRITE setPart NOTIFY partChanged)
    Q_PROPERTY(QColor color MEMBER m_color NOTIFY colorsChanged)
    Q_PROPERTY(QColor gridColor MEMBER m_gridColor NOTIFY colorsChanged)
    Q_PROPERTY(QColor textColor MEMBER m_textColor NOTIFY colorsChanged)
    Q_PROPERTY(QColor lowColor MEMBER m_lowColor NOTIFY colorsChanged)
    Q_PROPERTY(QColor highColor MEMBER m_highColor NOTIFY colorsChanged)

public:
    explicit Graph(QQuickItem *parent = nullptr);

    Part *part() const { return m_part; }
    void setPart(Part *part);

    void paint(QPainter *painter) override;

signals:
    void partChanged();
    void colorsChanged();

private:
    struct Scale {
        double from;
        double to;
        double step;
    };
    Scale scale() const;

    QPointer<Part> m_part;
    QColor m_color;
    QColor m_gridColor;
    QColor m_textColor;
    QColor m_lowColor;
    QColor m_highColor;
};
