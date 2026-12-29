#pragma once

#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QStringList>

// One fan or one temperature of a computer, with its last few minutes. The
// same object lives on while its computer's daemon reports it, so the window
// can bind to it.
class Part : public QObject {
    Q_OBJECT
    // The daemon's name for it, like "cpu-hotspot".
    Q_PROPERTY(QString name READ name CONSTANT)
    // "fan" or "temperature".
    Q_PROPERTY(QString kind READ kind CONSTANT)
    // What low and high are in: "percent" of full power, "rpm" or "celsius".
    Q_PROPERTY(QString unit READ unit CONSTANT)
    // RPM or °C; NaN without a reading.
    Q_PROPERTY(double value READ value NOTIFY changed)
    // Where a fan is between low and high, or the speed a temperature asks for.
    Q_PROPERTY(double percent READ percent NOTIFY changed)
    // It should turn and doesn't, or it can't be read.
    Q_PROPERTY(bool failed READ failed NOTIFY changed)
    // For a fan: the temperatures it follows, and the one that sets its speed.
    Q_PROPERTY(QStringList follows READ follows NOTIFY changed)
    Q_PROPERTY(QString ledBy READ ledBy NOTIFY changed)
    // The temperature the daemon works with, which it averages and holds while it
    // falls; NaN before the first reading, and for a fan.
    Q_PROPERTY(double temp READ temp NOTIFY changed)
    // How far back the graph goes: as far as there are samples, up to five
    // minutes.
    Q_PROPERTY(int minutes READ minutes NOTIFY changed)

    // A fan's idle and top speed, or where a temperature starts to speed the
    // fans up and where it has them at full speed.
    Q_PROPERTY(double low READ low NOTIFY numbersChanged)
    Q_PROPERTY(double high READ high NOTIFY numbersChanged)
    Q_PROPERTY(double defaultLow READ defaultLow NOTIFY numbersChanged)
    Q_PROPERTY(double defaultHigh READ defaultHigh NOTIFY numbersChanged)
    // The rest of a temperature's curve: how much it bends between low and high
    // (1 is straight), the seconds it averages over, and by how many degrees the
    // temperature must fall before the fans slow down.
    Q_PROPERTY(double exponent READ exponent NOTIFY numbersChanged)
    Q_PROPERTY(double average READ average NOTIFY numbersChanged)
    Q_PROPERTY(double hysteresis READ hysteresis NOTIFY numbersChanged)
    // Whether any of these isn't what putting it back would bring.
    Q_PROPERTY(bool moved READ moved NOTIFY numbersChanged)
    // How far low and high go, and in which steps.
    Q_PROPERTY(double from READ from CONSTANT)
    Q_PROPERTY(double to READ to CONSTANT)
    Q_PROPERTY(double step READ step CONSTANT)
    // The lowest speed a graphics card's fans can be set to. At 0 the card runs
    // them itself, and nothing goes in between. 0 for other fans.
    Q_PROPERTY(double lowest READ lowest NOTIFY numbersChanged)

public:
    struct Range {
        double low = 0;
        double high = 0;
        bool operator==(const Range &other) const { return low == other.low && high == other.high; }
    };
    // What the user can change.
    struct Numbers {
        Range range;
        double exponent = 1;
        double average = 0;
        double hysteresis = 0;
        bool operator==(const Numbers &other) const {
            return range == other.range && exponent == other.exponent && average == other.average
                && hysteresis == other.hysteresis;
        }
    };
    struct Sample {
        qint64 at; // ms on a clock that never jumps
        double value;
    };
    static constexpr qint64 Minute = 60 * 1000;
    static constexpr int MostMinutes = 5;

    // A part as the daemon's state describes it.
    Part(const QString &kind, const QJsonObject &state, QObject *parent = nullptr);

    QString name() const { return m_name; }
    QString kind() const { return m_kind; }
    QString unit() const { return m_unit; }
    bool isFan() const { return m_kind == "fan"; }
    double value() const { return m_value; }
    double percent() const { return m_percent; }
    bool failed() const { return m_failed; }
    QStringList follows() const { return m_follows; }
    QString ledBy() const { return m_ledBy; }
    int minutes() const { return m_minutes; }
    double temp() const { return m_temp; }
    double low() const { return m_now.range.low; }
    double high() const { return m_now.range.high; }
    double defaultLow() const { return m_default.range.low; }
    double defaultHigh() const { return m_default.range.high; }
    double exponent() const { return m_now.exponent; }
    double average() const { return m_now.average; }
    double hysteresis() const { return m_now.hysteresis; }
    bool moved() const { return !(m_now == m_default); }
    double from() const { return m_limits.low; }
    double to() const { return m_limits.high; }
    double step() const { return m_unit == "rpm" ? 50 : 1; }
    double lowest() const { return m_lowest; }

    const Numbers &numbers() const { return m_now; }
    const Numbers &defaultNumbers() const { return m_default; }
    const QList<Sample> &samples() const { return m_samples; }

    // Whether this state describes this very part.
    bool is(const QString &kind, const QJsonObject &state) const;
    // Takes the state's values. Its numbers count only when no newer ones are on
    // their way to the daemon.
    void read(const QJsonObject &state, bool takeNumbers);
    // Changes the numbers here at once, kept in order and within the limits.
    void setNumbers(Numbers numbers);
    // The speed its curve asks for at a temperature, in percent.
    double percentAt(double temp) const;

    static qint64 now();

signals:
    void changed();
    void numbersChanged();

private:
    static QString unitOf(const QString &kind, const QJsonObject &state);
    static Range limitsOf(const QString &kind, const QJsonObject &state);

    QString m_name;
    QString m_kind;
    QString m_unit;
    double m_value;
    double m_temp;
    double m_percent = 0;
    bool m_failed = false;
    QStringList m_follows;
    QString m_ledBy;
    Numbers m_now;
    Numbers m_default;
    Range m_limits;
    double m_lowest = 0;
    QList<Sample> m_samples;
    int m_minutes = 1;
};
