#pragma once

#include <QList>
#include <QObject>
#include <QProcess>
#include <QStringList>
#include <QTimer>

#include "computer.h"

// The computers whose fans can be seen: this one, and those on the tailnet
// that run t2fanrd and let this user in over SSH.
class Backend : public QObject {
    Q_OBJECT
    // This computer first, then the others that have answered, by name.
    Q_PROPERTY(QList<QObject *> computers READ computers NOTIFY computersChanged)
    Q_PROPERTY(Computer *current READ current NOTIFY currentChanged)

public:
    struct Options {
        // This computer's daemon.
        QString socket = "/run/t2fanrd.sock";
        // Lists the tailnet's computers as JSON; empty for this one only.
        QStringList peers = {"tailscale", "status", "--json"};
        // Keeps which computer was shown last; empty to forget it.
        QString settings;
    };

    explicit Backend(const Options &options, QObject *parent = nullptr);

    QList<QObject *> computers() const;
    Computer *current() const { return m_current; }
    // Shows a computer by its place in the list.
    Q_INVOKABLE void pick(int index);

    // The Linux computers that are online and belong to this user, by the names
    // SSH reaches them under.
    static QStringList readPeers(const QByteArray &status);

signals:
    void computersChanged();
    void currentChanged();

private:
    void findPeers();
    void add(const QString &host);
    void meet(Computer *computer);
    void show(Computer *computer);

    Options m_options;
    Computer *m_here;
    QList<Computer *> m_others;
    Computer *m_current;
    // The computer shown last time, until it answers or the user picks one.
    QString m_wanted;
    bool m_picked = false;
    QProcess m_status;
    QTimer m_again;
};
