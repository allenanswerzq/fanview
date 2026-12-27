#include "curve.h"

#include <QFontMetricsF>
#include <QGuiApplication>
#include <QLocale>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <cmath>

namespace {

QFont smallFont() {
    QFont font = QGuiApplication::font();
    font.setPixelSize(12);
    return font;
}

} // namespace

Curve::Curve(QQuickItem *parent) : QQuickPaintedItem(parent) {
    setAntialiasing(true);
    connect(this, &Curve::colorsChanged, this, [this] { update(); });
}

void Curve::setPart(Part *part) {
    if (m_part == part)
        return;
    if (m_part)
        m_part->disconnect(this);
    m_part = part;
    if (m_part) {
        connect(m_part, &Part::changed, this, [this] { update(); });
        connect(m_part, &Part::numbersChanged, this, [this] { update(); });
    }
    emit partChanged();
    update();
}

QRectF Curve::plot() const {
    // Room for the top line's number, and for the temperatures below.
    const double text = QFontMetricsF(smallFont()).height();
    return QRectF(0, text, width(), std::max(1.0, height() - 2 * text - 5));
}

void Curve::geometryChange(const QRectF &now, const QRectF &before) {
    QQuickPaintedItem::geometryChange(now, before);
    if (now.size() != before.size())
        emit plotChanged();
}

void Curve::paint(QPainter *painter) {
    if (!m_part || m_part->isFan() || width() < 1)
        return;
    const QFont font = smallFont();
    painter->setFont(font);
    const QFontMetricsF metrics(font);
    const QRectF plot = this->plot();
    const double from = m_part->from();
    const double to = m_part->to();
    const auto x = [&](double temp) { return plot.left() + (temp - from) / (to - from) * plot.width(); };
    const auto y = [&](double percent) { return plot.bottom() - percent / 100 * plot.height(); };

    for (int percent = 0; percent <= 100; percent += 50) {
        const double at = std::round(y(percent)) + 0.5;
        painter->setPen(QPen(m_gridColor, 1));
        painter->drawLine(QPointF(plot.left(), at), QPointF(plot.right(), at));
        if (percent > 0) {
            painter->setPen(m_textColor);
            painter->drawText(QPointF(plot.left(), at - 4), tr("%1%").arg(QLocale().toString(percent)));
        }
    }
    painter->setPen(m_textColor);
    for (int temp = int(std::ceil(from / 20)) * 20; temp <= to; temp += 20) {
        const QString text = tr("%1 °C").arg(QLocale().toString(temp));
        const double wide = metrics.horizontalAdvance(text);
        const double left = std::clamp(x(temp) - wide / 2, plot.left(), plot.right() - wide);
        painter->drawText(QPointF(left, plot.bottom() + 5 + metrics.ascent()), text);
    }

    painter->setRenderHint(QPainter::Antialiasing);
    QPainterPath line(QPointF(plot.left(), y(0)));
    constexpr int Pieces = 60;
    for (int i = 0; i <= Pieces; ++i) {
        const double temp = m_part->low() + (m_part->high() - m_part->low()) * i / Pieces;
        line.lineTo(x(temp), y(m_part->percentAt(temp)));
    }
    line.lineTo(plot.right(), y(100));
    QPainterPath area = line;
    area.lineTo(plot.bottomRight());
    area.lineTo(plot.bottomLeft());
    area.closeSubpath();
    QColor fill = m_color;
    fill.setAlphaF(0.14f);
    painter->fillPath(area, fill);
    painter->strokePath(line, QPen(m_color, 2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));

    if (std::isnan(m_part->temp()))
        return;
    const double temp = std::clamp(m_part->temp(), from, to);
    const QPointF now(x(temp), y(m_part->percentAt(temp)));
    QColor stem = m_dotColor;
    stem.setAlphaF(0.4f);
    painter->setPen(QPen(stem, 1));
    // All the way up, to be seen when a grip covers the dot.
    painter->drawLine(QPointF(now.x(), plot.top()), QPointF(now.x(), plot.bottom()));
    painter->setPen(Qt::NoPen);
    painter->setBrush(m_dotColor);
    painter->drawEllipse(now, 4.5, 4.5);
}
