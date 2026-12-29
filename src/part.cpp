#include "part.h"

#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonValue>

#include <algorithm>
#include <cmath>
#include <limits>

namespace {

constexpr double None = std::numeric_limits<double>::quiet_NaN();

// The hottest of a temperature's sensors, as they read right now.
double hottest(const QJsonArray &sensors) {
    double found = None;
    for (const QJsonValue &sensor : sensors) {
        const double temp = sensor["temp"].toDouble(None);
        if (!std::isnan(temp) && !(found >= temp))
            found = temp;
    }
    return found;
}

Part::Numbers curveNumbers(const QJsonObject &numbers) {
    return {{numbers["low"].toDouble(), numbers["high"].toDouble()},
            numbers["exponent"].toDouble(1),
            numbers["average"].toDouble(),
            numbers["hysteresis"].toDouble()};
}

// The daemon keeps two decimals.
double tidy(double value) { return std::round(value * 100) / 100; }

} // namespace

Part::Part(const QString &kind, const QJsonObject &state, QObject *parent)
    : QObject(parent), m_name(state["name"].toString()), m_kind(kind), m_unit(unitOf(kind, state)), m_value(None),
      m_temp(None), m_limits(limitsOf(kind, state)) {
    read(state, true);
}

qint64 Part::now() {
    static const QElapsedTimer clock = [] {
        QElapsedTimer started;
        started.start();
        return started;
    }();
    return clock.elapsed();
}

QString Part::unitOf(const QString &kind, const QJsonObject &state) {
    return kind == "fan" ? state["unit"].toString() : QStringLiteral("celsius");
}

Part::Range Part::limitsOf(const QString &kind, const QJsonObject &state) {
    if (kind == "fan")
        return {state["limit_min"].toDouble(), state["limit_max"].toDouble()};
    // Below 30 °C the fans would never rest, and above 100 °C they would come
    // too late, unless the config says so.
    const Range range = curveNumbers(state["default"].toObject()).range;
    return {std::min(30.0, range.low), std::max(100.0, range.high)};
}

bool Part::is(const QString &kind, const QJsonObject &state) const {
    const Range limits = limitsOf(kind, state);
    return m_kind == kind && m_name == state["name"].toString() && m_unit == unitOf(kind, state) && m_limits == limits;
}

void Part::read(const QJsonObject &state, bool takeNumbers) {
    m_percent = state["percent"].toDouble();
    const double lowest = state["lowest"].toDouble();
    Numbers numbers;
    Numbers defaults;
    if (isFan()) {
        m_value = state["rpm"].toDouble(None);
        m_failed = state["stuck"].toBool();
        m_ledBy = state["led_by"].toString();
        m_follows = state["follows"].toVariant().toStringList();
        numbers.range = {state["min"].toDouble(), state["max"].toDouble()};
        defaults.range = {state["default_min"].toDouble(), state["default_max"].toDouble()};
    } else {
        m_value = hottest(state["sensors"].toArray());
        m_temp = state["temp"].toDouble(None);
        m_failed = state["error"].isString();
        numbers = curveNumbers(state["now"].toObject());
        defaults = curveNumbers(state["default"].toObject());
    }

    const qint64 at = now();
    m_samples.append({at, m_value});
    const auto kept = std::find_if(m_samples.cbegin(), m_samples.cend(),
                                   [at](const Sample &sample) { return sample.at >= at - MostMinutes * Minute; });
    // One older sample stays, so the line starts at the graph's edge.
    if (const auto old = kept - m_samples.cbegin(); old > 1)
        m_samples.remove(0, old - 1);
    m_minutes = int(std::clamp<qint64>((at - m_samples.first().at) / Minute + 1, 1, MostMinutes));

    if (!takeNumbers)
        numbers = m_now;
    if (!(numbers == m_now) || !(defaults == m_default) || lowest != m_lowest) {
        m_now = numbers;
        m_default = defaults;
        m_lowest = lowest;
        emit numbersChanged();
    }
    emit changed();
}

void Part::setNumbers(Numbers numbers) {
    Range &range = numbers.range;
    range.low = std::clamp(range.low, m_limits.low, m_limits.high - step());
    range.high = std::clamp(range.high, std::max(m_limits.low, m_lowest) + step(), m_limits.high);
    // A step into the gap below the lowest speed goes across it.
    if (range.low != m_now.range.low && range.low > m_limits.low && range.low < m_lowest)
        range.low = range.low > m_now.range.low ? m_lowest : m_limits.low;
    // The end that moved gives way to the other one.
    if (range.low > range.high - step()) {
        if (range.low != m_now.range.low)
            range.low = range.high - step();
        else
            range.high = range.low + step();
    }
    // Further out the curve hardly changes any more. What the config has beyond
    // that stays until it is changed.
    const auto within = [](double value, double least, double most, double now) {
        return value == now ? value : tidy(std::clamp(value, least, most));
    };
    numbers.exponent = within(numbers.exponent, 0.2, 5, m_now.exponent);
    numbers.average = within(numbers.average, 0, 120, m_now.average);
    numbers.hysteresis = within(numbers.hysteresis, 0, 20, m_now.hysteresis);
    if (numbers == m_now)
        return;
    m_now = numbers;
    emit numbersChanged();
}

double Part::percentAt(double temp) const {
    const Range &range = m_now.range;
    return 100 * std::pow(std::clamp((temp - range.low) / (range.high - range.low), 0.0, 1.0), m_now.exponent);
}
