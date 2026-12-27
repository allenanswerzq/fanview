#include "backend.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QSysInfo>

#include <algorithm>

namespace {

// How often to look for computers that came online.
constexpr int PeersMs = 60 * 1000;
constexpr auto ComputerKey = "computer";

} // namespace

Backend::Backend(const Options &options, QObject *parent)
    : QObject(parent), m_options(options),
      m_here(new Computer(QSysInfo::machineHostName(), {options.socket, {}}, this)), m_current(m_here) {
    if (!options.settings.isEmpty())
        m_wanted = QSettings(options.settings, QSettings::IniFormat).value(ComputerKey).toString();
    if (options.peers.isEmpty())
        return;
    connect(&m_status, &QProcess::finished, this, [this] {
        for (const QString &host : readPeers(m_status.readAllStandardOutput()))
            add(host);
    });
    connect(&m_again, &QTimer::timeout, this, &Backend::findPeers);
    m_again.start(PeersMs);
    findPeers();
}

QList<QObject *> Backend::computers() const {
    QList<QObject *> found{m_here};
    for (Computer *computer : m_others)
        if (computer->known())
            found.append(computer);
    return found;
}

void Backend::pick(int index) {
    const QList<QObject *> found = computers();
    if (index < 0 || index >= found.size())
        return;
    m_picked = true;
    auto *computer = static_cast<Computer *>(found[index]);
    if (!m_options.settings.isEmpty())
        QSettings(m_options.settings, QSettings::IniFormat).setValue(ComputerKey, computer->name());
    show(computer);
}

QStringList Backend::readPeers(const QByteArray &status) {
    const QJsonObject net = QJsonDocument::fromJson(status).object();
    const auto user = net["Self"]["UserID"];
    QStringList found;
    for (const QJsonValue &peer : net["Peer"].toObject()) {
        if (!peer["Online"].toBool() || peer["OS"].toString() != "linux" || peer["UserID"] != user)
            continue;
        if (const QString name = peer["DNSName"].toString().section('.', 0, 0); !name.isEmpty())
            found.append(name);
    }
    found.sort();
    return found;
}

void Backend::findPeers() {
    if (m_status.state() == QProcess::NotRunning)
        m_status.start(m_options.peers.first(), m_options.peers.mid(1));
}

void Backend::add(const QString &host) {
    const auto place = std::lower_bound(m_others.cbegin(), m_others.cend(), host,
                                        [](Computer *other, const QString &name) { return other->name() < name; });
    if (place != m_others.cend() && (*place)->name() == host)
        return;
    auto *computer = new Computer(host, {{}, Computer::sshCommand(host)}, this);
    m_others.insert(place, computer);
    // Its first answer puts it in the list.
    connect(computer, &Computer::partsChanged, this, [this, computer] { meet(computer); }, Qt::SingleShotConnection);
}

void Backend::meet(Computer *computer) {
    emit computersChanged();
    // The one shown last time, or any that works when this one has no t2fanrd.
    const bool wanted = computer->name() == m_wanted;
    if (!m_picked && (wanted || (m_current == m_here && !m_here->known())))
        show(computer);
}

void Backend::show(Computer *computer) {
    if (m_current == computer)
        return;
    m_current = computer;
    emit currentChanged();
}
