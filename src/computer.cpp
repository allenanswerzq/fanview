#include "computer.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QLocalSocket>
#include <QProcess>

#include <algorithm>

namespace {

// The daemon sends its state every second.
constexpr int SilenceMs = 10 * 1000;
// Long enough for SSH to connect and log in.
constexpr int GreetingMs = 20 * 1000;
constexpr int LocalRetryMs = 2 * 1000;
constexpr int StrangerRetryMs = 5 * 60 * 1000;
constexpr int LongestRetryMs = 30 * 1000;
// While something is dragged, it goes out this often.
constexpr int PaceMs = 100;
// Exit status of ssh when it didn't get through.
constexpr int SshFailed = 255;

} // namespace

Computer::Computer(const QString &name, const Route &route, QObject *parent)
    : QObject(parent), m_name(name), m_route(route) {
    m_retry.setSingleShot(true);
    connect(&m_retry, &QTimer::timeout, this, &Computer::open);
    m_silence.setSingleShot(true);
    connect(&m_silence, &QTimer::timeout, this, [this] { close("lost", nextDelay()); });
    m_pace.setSingleShot(true);
    m_pace.setInterval(PaceMs);
    connect(&m_pace, &QTimer::timeout, this, &Computer::sendChanges);
    // After the caller has connected to the signals.
    m_retry.start(0);
}

Computer::~Computer() {
    if (m_link)
        m_link->disconnect(this);
    if (auto *process = qobject_cast<QProcess *>(m_link)) {
        process->kill();
        process->waitForFinished(1000);
    }
}

QStringList Computer::sshCommand(const QString &host) {
    // The desktop's launcher and SSH both start with a bare PATH, so the places
    // where people and Nix put programs are added on the other side.
    return {"ssh", "-T", "-o", "BatchMode=yes", "-o", "ConnectTimeout=8", "-o", "StrictHostKeyChecking=accept-new",
            "-o", "ServerAliveInterval=5", "-o", "ServerAliveCountMax=2", host,
            "PATH=\"$HOME/.local/bin:$PATH:/run/system-manager/sw/bin:$HOME/.nix-profile/bin\" exec t2fanrd ctl"};
}

QList<QObject *> Computer::parts() const {
    return QList<QObject *>(m_parts.cbegin(), m_parts.cend());
}

void Computer::open() {
    m_input.clear();
    m_silence.start(GreetingMs);
    if (m_route.command.isEmpty()) {
        auto *socket = new QLocalSocket(this);
        m_link = socket;
        connect(socket, &QLocalSocket::readyRead, this, &Computer::readLines);
        connect(socket, &QLocalSocket::disconnected, this, [this] { close("stopped", LocalRetryMs); });
        connect(socket, &QLocalSocket::errorOccurred, this, [this](QLocalSocket::LocalSocketError error) {
            close(error == QLocalSocket::SocketAccessError ? "denied" : "stopped", LocalRetryMs);
        });
        socket->connectToServer(m_route.socket);
        return;
    }
    auto *process = new QProcess(this);
    m_link = process;
    process->setProcessChannelMode(QProcess::SeparateChannels);
    process->setStandardErrorFile(QProcess::nullDevice());
    connect(process, &QProcess::readyReadStandardOutput, this, &Computer::readLines);
    connect(process, &QProcess::finished, this, [this](int code) {
        const bool away = code == SshFailed;
        close(away ? "lost" : "stopped", nextDelay());
    });
    connect(process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            close("lost", nextDelay());
    });
    process->start(m_route.command.first(), m_route.command.mid(1));
}

// A computer that never answered likely has no t2fanrd, and is asked rarely.
int Computer::nextDelay() {
    if (!m_known)
        return StrangerRetryMs;
    return std::min(LongestRetryMs, 1000 << std::min(m_losses++, 5));
}

void Computer::close(const QString &trouble, int retryMs) {
    if (!m_link)
        return;
    m_link->disconnect(this);
    auto *process = qobject_cast<QProcess *>(m_link);
    if (process && process->state() != QProcess::NotRunning) {
        connect(process, &QProcess::finished, process, &QObject::deleteLater);
        process->kill();
    } else {
        m_link->deleteLater();
    }
    m_link = nullptr;
    m_silence.stop();
    m_pace.stop();
    m_asked.clear();
    m_moved.clear();
    m_retry.start(retryMs);
    if (m_trouble != trouble) {
        m_trouble = trouble;
        m_message.clear();
        emit changed();
    }
}

void Computer::readLines() {
    m_input += m_link->readAll();
    qsizetype end;
    while (m_link && (end = m_input.indexOf('\n')) >= 0) {
        const QJsonObject message = QJsonDocument::fromJson(m_input.first(end)).object();
        m_input.remove(0, end + 1);
        if (message["state"].isObject()) {
            readState(message["state"].toObject());
        } else if (message["error"].isString()) {
            answered();
            m_message = message["error"].toString();
            emit changed();
        } else if (message.contains("done")) {
            answered();
        }
    }
}

void Computer::readState(const QJsonObject &state) {
    m_silence.start(SilenceMs);
    m_losses = 0;
    m_known = true;

    QList<std::pair<QString, QJsonObject>> described;
    for (const QJsonValue &fan : state["fans"].toArray())
        described.append({"fan", fan.toObject()});
    for (const QJsonValue &curve : state["curves"].toArray())
        described.append({"temperature", curve.toObject()});

    const bool same = std::equal(m_parts.cbegin(), m_parts.cend(), described.cbegin(), described.cend(),
                                 [](Part *part, const auto &now) { return part->is(now.first, now.second); });
    if (same) {
        for (qsizetype i = 0; i < m_parts.size(); ++i) {
            Part *part = m_parts[i];
            part->read(described[i].second, !m_asked.contains(part) && !m_moved.contains(part));
        }
    } else {
        // Another daemon or another config: nothing asked before counts.
        for (Part *part : std::as_const(m_parts))
            part->deleteLater();
        m_parts.clear();
        m_moved.clear();
        for (Part *&part : m_asked)
            part = nullptr;
        for (const auto &[kind, now] : std::as_const(described))
            m_parts.append(new Part(kind, now, this));
        emit partsChanged();
    }

    m_cpu = state["cpu"]["percent"].toDouble(std::numeric_limits<double>::quiet_NaN());
    m_programs = state["cpu"]["programs"].toArray().toVariantList();
    m_config = state["config"].toString();
    if (!m_asked.contains(nullptr))
        m_fullSpeed = state["full_speed"].toBool();
    // A notice shows while the daemon has it. Without one, the answer to the last
    // command stays.
    const QString notice = state["notice"].toString();
    if (!notice.isEmpty() || !m_notice.isEmpty() || !m_trouble.isEmpty())
        m_message = notice;
    m_notice = notice;
    m_trouble.clear();
    emit changed();
}

void Computer::answered() {
    if (!m_asked.isEmpty())
        m_asked.dequeue();
}

void Computer::send(const QJsonObject &command, Part *part) {
    if (!m_link)
        return;
    m_asked.enqueue(part);
    m_link->write(QJsonDocument(command).toJson(QJsonDocument::Compact) + '\n');
}

void Computer::setFullSpeed(bool on) {
    if (!m_trouble.isEmpty() || on == m_fullSpeed)
        return;
    m_fullSpeed = on;
    m_message.clear();
    send({{"full_speed", on}}, nullptr);
    emit changed();
}

void Computer::setRange(Part *part, double low, double high) {
    if (!m_parts.contains(part))
        return;
    Part::Numbers numbers = part->numbers();
    numbers.range = {low, high};
    change(part, numbers);
}

void Computer::setShape(Part *part, double exponent, double average, double hysteresis) {
    if (!m_parts.contains(part) || part->isFan())
        return;
    change(part, {part->numbers().range, exponent, average, hysteresis});
}

void Computer::change(Part *part, const Part::Numbers &numbers) {
    if (!m_trouble.isEmpty())
        return;
    const Part::Numbers before = part->numbers();
    part->setNumbers(numbers);
    if (part->numbers() == before)
        return;
    if (!m_message.isEmpty()) {
        m_message.clear();
        emit changed();
    }
    if (!m_moved.contains(part))
        m_moved.append(part);
    if (!m_pace.isActive())
        sendChanges();
}

void Computer::sendChanges() {
    if (m_moved.isEmpty())
        return;
    for (Part *part : std::exchange(m_moved, {})) {
        if (part->isFan())
            send({{"fan", QJsonObject{{"name", part->name()}, {"min", part->low()}, {"max", part->high()}}}}, part);
        else
            send({{"curve", QJsonObject{{"name", part->name()}, {"low", part->low()}, {"high", part->high()},
                                        {"exponent", part->exponent()}, {"average", part->average()},
                                        {"hysteresis", part->hysteresis()}}}}, part);
    }
    m_pace.start();
}

void Computer::putBack(Part *part) {
    if (!m_parts.contains(part) || !m_trouble.isEmpty() || !part->moved())
        return;
    m_moved.removeAll(part);
    part->setNumbers(part->defaultNumbers());
    send({{part->isFan() ? "reset_fan" : "reset_curve", part->name()}}, part);
}
