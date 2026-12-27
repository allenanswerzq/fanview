#include "graph.h"

#include <QGuiApplication>
#include <QLocale>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <cmath>

Graph::Graph(QQuickItem *parent) : QQuickPaintedItem(parent) {
    setAntialiasing(true);
    connect(this, &Graph::colorsChanged, this, [this] { update(); });
}

void Graph::setPart(Part *part) {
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

Graph::Scale Graph::scale() const {
    double least = INFINITY;
    double most = -INFINITY;
    for (const Part::Sample &sample : m_part->samples()) {
        if (std::isnan(sample.value))
            continue;
        least = std::min(least, sample.value);
        most = std::max(most, sample.value);
    }
    if (!m_part->isFan())
        return {std::min(40.0, std::floor(std::min(least, m_part->low()) / 20) * 20), 100, 20};
    // Four or five round steps, with room over the fastest.
    const double top = std::max(1000.0, most * 1.15);
    const double rough = top / 4;
    const double unit = std::pow(10, std::floor(std::log10(rough)));
    const double step = unit * (rough > 5 * unit ? 10 : rough > 2 * unit ? 5 : rough > unit ? 2 : 1);
    return {0, std::ceil(top / step) * step, step};
}

void Graph::paint(QPainter *painter) {
    if (!m_part || width() < 1 || height() < 1)
        return;
    QFont font = QGuiApplication::font();
    font.setPixelSize(12);
    painter->setFont(font);
    const QFontMetricsF metrics(font);

    const Scale scale = this->scale();
    // Room for the top line's number.
    const double top = metrics.height();
    const double bottom = height() - 1;
    const auto y = [&](double value) { return bottom - (value - scale.from) / (scale.to - scale.from) * (bottom - top); };
    const qint64 now = Part::now();
    const double span = double(m_part->minutes() * Part::Minute);
    const auto x = [&](qint64 at) { return width() * (1 - double(now - at) / span); };

    for (double value = scale.from; value <= scale.to + scale.step / 2; value += scale.step) {
        const double at = std::round(y(value)) + 0.5;
        painter->setPen(QPen(m_gridColor, 1));
        painter->drawLine(QPointF(0, at), QPointF(width(), at));
        // The lowest line has no room under the next one's number in a small
        // window, and says the least.
        if (value > scale.from) {
            painter->setPen(m_textColor);
            painter->drawText(QPointF(0, at - 4), QLocale().toString(value, 'f', 0) + (m_part->isFan() ? "" : " °C"));
        }
    }

    // A line per unbroken run of readings, over a faint fill.
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setClipRect(QRectF(0, 0, width(), height()));
    QColor fill = m_color;
    fill.setAlphaF(0.14f);
    QPainterPath line;
    double started = 0;
    double last = 0;
    const auto finish = [&] {
        if (line.elementCount() > 1) {
            QPainterPath area = line;
            area.lineTo(last, bottom);
            area.lineTo(started, bottom);
            area.closeSubpath();
            painter->fillPath(area, fill);
            painter->strokePath(line, QPen(m_color, 2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        }
        line = {};
    };
    qint64 before = 0;
    for (const Part::Sample &sample : m_part->samples()) {
        // A gap, when the computer was away, stays one.
        if (std::isnan(sample.value) || (!line.isEmpty() && sample.at - before > 5000))
            finish();
        before = sample.at;
        if (std::isnan(sample.value))
            continue;
        const QPointF point(x(sample.at), y(std::clamp(sample.value, scale.from, scale.to)));
        if (line.elementCount() == 0) {
            line.moveTo(point);
            started = point.x();
        } else {
            line.lineTo(point);
        }
        last = point.x();
    }
    finish();

    if (!m_part->isFan()) {
        for (const auto &[value, color] : {std::pair(m_part->low(), m_lowColor), std::pair(m_part->high(), m_highColor)}) {
            const double at = std::round(y(value)) + 0.5;
            painter->setPen(QPen(color, 1.5, Qt::DashLine));
            // Clear of the numbers.
            painter->drawLine(QPointF(metrics.horizontalAdvance("100 °C") + 8, at), QPointF(width(), at));
        }
    }
}
