#pragma once

#include <QByteArray>
#include <QHash>
#include <QIODevice>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QQueue>
#include <QTimer>
#include <QVariantList>

#include <limits>

#include "part.h"

// The fans of one computer, through its t2fanrd: this computer's over the
// daemon's socket, another's through "t2fanrd ctl" over SSH. It comes back by
// itself after the daemon or the network was away.
class Computer : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString name READ name CONSTANT)
    // Empty while the daemon answers, else why not: "connecting", "stopped"
    // (no daemon, or without a socket), "denied" or "lost".
    Q_PROPERTY(QString trouble READ trouble NOTIFY changed)
    // Something the daemon says went wrong, in its words.
    Q_PROPERTY(QString message READ message NOTIFY changed)
    // The daemon's config file on that computer, where it saves what changes here.
    Q_PROPERTY(QString config READ config NOTIFY changed)
    Q_PROPERTY(bool fullSpeed READ fullSpeed WRITE setFullSpeed NOTIFY changed)
    // The fans, then the temperatures.
    Q_PROPERTY(QList<QObject *> parts READ parts NOTIFY partsChanged)
    // How busy the processor is, in percent of all its cores together, and the
    // programs that use the most of it, busiest first, each with a name, a number
    // of processes and a percent. NaN until the daemon has measured it, and with
    // one that is too old to.
    Q_PROPERTY(double cpu READ cpu NOTIFY changed)
    Q_PROPERTY(QVariantList programs READ programs NOTIFY changed)

public:
    // How to reach the daemon: a socket here, or a command that talks to it.
    struct Route {
        QString socket;
        QStringList command;
    };

    Computer(const QString &name, const Route &route, QObject *parent = nullptr);
    ~Computer() override;

    // The SSH command that reaches a computer's daemon.
    static QStringList sshCommand(const QString &host);

    QString name() const { return m_name; }
    QString trouble() const { return m_trouble; }
    QString message() const { return m_message; }
    QString config() const { return m_config; }
    bool fullSpeed() const { return m_fullSpeed; }
    QList<QObject *> parts() const;
    double cpu() const { return m_cpu; }
    QVariantList programs() const { return m_programs; }
    // Whether its daemon has ever answered.
    bool known() const { return m_known; }

    void setFullSpeed(bool on);
    // Moves both ends of a part's range, here at once and on the computer
    // right after.
    Q_INVOKABLE void setRange(Part *part, double low, double high);
    // The same for the rest of a temperature's curve.
    Q_INVOKABLE void setShape(Part *part, double exponent, double average, double hysteresis);
    // Back to what the config file said before the changes made here.
    Q_INVOKABLE void putBack(Part *part);

signals:
    void changed();
    void partsChanged();

private:
    void open();
    void close(const QString &trouble, int retryMs);
    void readLines();
    void readState(const QJsonObject &state);
    void answered();
    void send(const QJsonObject &command, Part *part);
    void change(Part *part, const Part::Numbers &numbers);
    void sendChanges();
    int nextDelay();

    QString m_name;
    Route m_route;
    QString m_trouble = "connecting";
    QString m_message;
    QString m_notice;
    QString m_config;
    bool m_known = false;
    bool m_fullSpeed = false;
    QList<Part *> m_parts;
    double m_cpu = std::numeric_limits<double>::quiet_NaN();
    QVariantList m_programs;

    QIODevice *m_link = nullptr;
    QByteArray m_input;
    QTimer m_retry;
    QTimer m_silence;
    int m_losses = 0;

    // What each command that waits for an answer is about: a part, or null for
    // the full speed switch. Until then the daemon's older value doesn't count.
    QQueue<Part *> m_asked;
    // Parts that changed since they were last sent.
    QList<Part *> m_moved;
    QTimer m_pace;
};
