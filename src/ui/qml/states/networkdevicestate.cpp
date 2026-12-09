#include "networkpagestate.h"
#include "platform/network/common/iec61850dualnetworkpolicy.h"
#include "platform/network/common/iec61850networkvalidation.h"
#include "pointmatch/common/core/projectmode.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QUuid>
#include <QtConcurrentRun>

namespace {
bool canBeCurrentDevice(const QVariantMap &device, const QString &role)
{
    return device.value("enabled").toBool() && device.value("role").toString() == role;
}

QString currentDeviceRole(const QString &mode)
{
    return ProjectMode::uiPolicy(mode).masterStationPointMatch ? QStringLiteral("master") : QStringLiteral("remote");
}
}

QVariantList NetworkPageState::receivers() const
{
    QVariantList rows;
    for (const auto &r : m_receivers.receivers) rows.append(QVariantMap{{"name", r.name}, {"role", r.role}, {"ip", r.ip}, {"ipB", r.ipB}, {"directInterface", r.directInterface}, {"localIp", r.localIp}, {"localMask", r.localMask}, {"gateway", r.localGateway}, {"enabled", r.enabled}});
    return rows;
}

QStringList NetworkPageState::masterReceiverAddresses(const QString &leg) const
{
    const bool legB = leg == QLatin1String("B");
    const auto &server = m_config.server;
    if ((!legB && leg != QLatin1String("A")) || (!server.dualNetworkEnabled && leg != server.netType))
        return {};

    QStringList addresses;
    for (const auto &receiver : m_receivers.receivers) {
        const auto &ip = legB ? receiver.ipB : receiver.ip;
        if (receiver.enabled && receiver.role == QLatin1String("remote") && !ip.isEmpty())
            addresses.append(ip);
    }
    return addresses;
}

QString NetworkPageState::masterReceiverIssue() const
{
    if (!m_masterReceiverSessions.isEmpty()) return {};

    QStringList expected;
    for (const auto &leg : {QStringLiteral("A"), QStringLiteral("B")}) {
        const auto allowed = masterReceiverAddresses(leg);
        for (const auto &receiver : m_receivers.receivers) {
            const auto &ip = leg == QLatin1String("A") ? receiver.ip : receiver.ipB;
            if (receiver.enabled && receiver.role == QLatin1String("remote") && allowed.contains(ip))
                expected.append(QStringLiteral("%1：%2 网 %3").arg(
                    receiver.name.isEmpty() ? QStringLiteral("远动机") : receiver.name, leg, ip));
        }
    }
    QStringList observed;
    for (const auto &session : m_sessions) {
        const auto leg = session.value("leg").toString();
        const auto ip = session.value("remoteIp").toString();
        observed.append(QStringLiteral("%1 %2")
            .arg(leg.isEmpty() ? QStringLiteral("未知网侧") : leg + QStringLiteral(" 网"),
                 ip.isEmpty() ? QStringLiteral("未知源 IP") : ip));
    }
    observed.removeDuplicates();
    observed.sort();
    if (observed.size() > 3) {
        observed = observed.mid(0, 3);
        observed.append(QStringLiteral("…"));
    }
    const auto targets = expected.join(QStringLiteral("；"));
    const auto sources = observed.join(QStringLiteral("、"));
    if (expected.isEmpty())
        return observed.isEmpty() ? QStringLiteral("当前没有 61850 客户端接入，且未配置启用的远动机源 IP")
            : QStringLiteral("已检测到 61850 客户端（%1），但未配置启用的远动机源 IP").arg(sources);
    if (observed.isEmpty())
        return QStringLiteral("当前没有 61850 客户端接入。期望源 IP（%1）").arg(targets);
    return QStringLiteral("已检测到 61850 客户端，但源 IP 或网侧与远动机配置不匹配。期望源 IP（%1）；实际来源（%2）")
        .arg(targets, sources);
}

bool NetworkPageState::deviceEditable() const
{
    return canOperate() && m_ready && !parametersFrozen() && !busy()
        && !startupInProgress() && !active104() && !activeServer() && m_preview.isEmpty();
}

QVariantList NetworkPageState::devices() const
{
    QVariantList rows;
    int channel = 0, receiver = 0;
    const auto policy = ProjectMode::uiPolicy(projectMode());
    for (const auto &entry : m_devices) {
        auto row = entry.toMap();
        const auto role = row.value("role").toString();
        const bool has104 = policy.channel104 && (policy.masterStationPointMatch ? role == "master" : role == "remote");
        const bool has61850 = policy.channel61850 && role != "master";
        row.insert("channelIndex", has104 ? channel++ : -1);
        row.insert("receiverIndex", has61850 ? receiver++ : -1);
        row.insert("current", row.value("id").toString() == m_currentDeviceId);
        rows.append(row);
    }
    return rows;
}

bool NetworkPageState::loadDevices()
{
    m_devices.clear();
    const auto config = QJsonDocument::fromJson(m_config.client.deviceConfigJson.toUtf8()).object();
    if (config.value("version").toInt() == 1) {
        for (const auto &item : config.value("devices").toArray()) m_devices.append(item.toObject().toVariantMap());
        m_currentDeviceId = config.value("currentDeviceId").toString();
        m_sntpSide = availableTimeSyncSide(config.value("sntpSide").toString());
    }
    const auto makeDevice = [](const QString &role) {
        return QVariantMap{{"id", QUuid::createUuid().toString(QUuid::WithoutBraces)},
                           {"role", role}, {"enabled", true},
                           {"iedCarrier", role == "remote"},
                           {"localMask", QStringLiteral("255.255.255.0")},
                           {"clientMask", QStringLiteral("255.255.255.0")}};
    };
    if (m_devices.isEmpty()) {
        if (m_config.client.mask.isEmpty()) m_config.client.mask = QStringLiteral("255.255.255.0");
        if (m_config.server.localMask.isEmpty()) m_config.server.localMask = QStringLiteral("255.255.255.0");
        if (m_config.server.localMaskB.isEmpty()) m_config.server.localMaskB = QStringLiteral("255.255.255.0");
        const auto policy = ProjectMode::uiPolicy(projectMode());
        if (policy.masterStationPointMatch) m_devices.append(makeDevice(QStringLiteral("master")));
        m_devices.append(makeDevice(QStringLiteral("remote")));
        if (policy.channelBackend || policy.sequenceForwarding) m_devices.append(makeDevice(QStringLiteral("backend")));
    }
    const auto policy = ProjectMode::uiPolicy(projectMode());
    int remotes = 0, backends = 0, masters = 0;
    for (const auto &entry : m_devices) {
        const auto role = entry.toMap().value("role").toString();
        if (role == "remote") ++remotes;
        else if (role == "backend") ++backends;
        else if (role == "master") ++masters;
    }
    const bool invalid = policy.masterStationPointMatch
        ? masters != 1 || remotes != 1 || backends != 0
        : masters != 0 || (policy.channel104 && (remotes < 1 || remotes > policy.max104Channels))
            || (!policy.channel61850 && backends != 0) || (policy.sequenceForwarding && remotes + backends == 0);
    if (invalid) {
        setLoadMessage(QStringLiteral("设备通道配置与当前工程模式不匹配。"));
        return false;
    }
    projectDevices();
    emit devicesChanged();
    return true;
}

void NetworkPageState::projectDevices(bool notify)
{
    const auto role = currentDeviceRole(projectMode());
    QString selectedId;
    for (const auto &entry : m_devices) {
        const auto device = entry.toMap();
        if (!canBeCurrentDevice(device, role)) continue;
        const auto id = device.value("id").toString();
        if (selectedId.isEmpty()) selectedId = id;
        if (id == m_currentDeviceId) { selectedId = id; break; }
    }
    m_currentDeviceId = selectedId;
    auto &client = m_config.client;
    client.channels = QVector<Iec104ChannelConfig>(4);
    m_receivers.receivers.clear();
    m_channelCount = 0;
    projectSwitchInterface();
    bool directClientConfigured = false;
    int remoteNumber = 0, backendNumber = 0;
    for (const auto &entry : devices()) {
        const auto row = entry.toMap();
        const int channel = row.value("channelIndex").toInt();
        if (channel >= 0 && channel < max104Channels()) {
            client.channels[channel] = {row.value("ip104").toString().trimmed(), row.value("enabled").toBool()};
            ++m_channelCount;
            if (m_receivers.directLink && row.value("enabled").toBool() && !directClientConfigured) {
                client.netcard = row.value("clientCard").toString();
                client.ip = row.value("clientIp").toString();
                client.mask = row.value("clientMask").toString();
                client.gateway = row.value("clientGateway").toString();
                directClientConfigured = true;
            }
            if (row.value("current").toBool()) client.activeChannel = channel;
        }
        if (row.value("receiverIndex").toInt() >= 0) {
            Iec61850ReceiverEntry receiver;
            receiver.role = row.value("role").toString();
            receiver.name = receiver.role == "backend" ? QStringLiteral("监控后台 %1").arg(++backendNumber)
                                                        : QStringLiteral("远动机 %1").arg(++remoteNumber);
            receiver.ip = row.value("ip").toString().trimmed();
            receiver.ipB = row.value("ipB").toString().trimmed();
            receiver.directInterface = row.value("directInterface").toString().trimmed();
            receiver.enabled = row.value("enabled").toBool();
            m_receivers.receivers.append(receiver);
        }
    }
    if (m_receivers.directLink && ProjectMode::uiPolicy(projectMode()).sequenceForwarding) {
        for (const auto &entry : devices()) {
            const auto row = entry.toMap();
            if (!row.value("enabled").toBool() || !row.value("iedCarrier").toBool()) continue;
            const int index = row.value("receiverIndex").toInt();
            if (index >= 0 && index < m_receivers.receivers.size()) m_receivers.receivers.move(index, 0);
            break;
        }
    }
    m_channelCount = qMax(1, m_channelCount);
    client.activeChannel = qBound(0, client.activeChannel, 3);
    client.remoteIp = client.channels.value(client.activeChannel).remoteIp;
    if (notify) emit receiversChanged();
}

void NetworkPageState::serializeDevices()
{
    QJsonArray rows;
    for (const auto &entry : m_devices) rows.append(QJsonObject::fromVariantMap(entry.toMap()));
    const QJsonObject config{{"version", 1}, {"devices", rows}, {"currentDeviceId", m_currentDeviceId}, {"sntpSide", m_sntpSide}};
    m_config.client.deviceConfigJson = QString::fromUtf8(QJsonDocument(config).toJson(QJsonDocument::Compact));
}

QString NetworkPageState::receiverNetworkForSave() const
{
    auto next = QJsonDocument::fromJson(Iec61850ReceiverConfigPolicy::encode(m_receivers).toUtf8()).object();
    auto previous = QJsonDocument::fromJson(m_config.server.receiverNetworkJson.toUtf8()).object();
    const auto carrier = previous.take(QStringLiteral("directCarrier"));
    const auto carrierObject = carrier.toObject();
    bool carrierMatches = false;
    for (const auto &receiver : m_receivers.receivers) {
        if (!receiver.enabled) continue;
        carrierMatches = !receiver.directInterface.isEmpty()
            && receiver.directInterface == carrierObject.value("interface").toString()
            && !carrierObject.value("ip").toString().isEmpty()
            && carrierObject.value("mask").toString() == "255.255.255.255";
        break;
    }
    const QSet<QString> previousIeds(m_config.server.selectedIeds.cbegin(), m_config.server.selectedIeds.cend());
    const QSet<QString> selectedIeds(m_selectedIeds.cbegin(), m_selectedIeds.cend());
    if (m_receivers.directLink && !m_config.server.dualNetworkEnabled && !m_config.scdChanged
        && carrierMatches && carrierObject.value("leg").toString() == m_config.server.netType
        && previous == next && previousIeds == selectedIeds)
        next.insert(QStringLiteral("directCarrier"), carrier);
    return QString::fromUtf8(QJsonDocument(next).toJson(QJsonDocument::Compact));
}

void NetworkPageState::addDevice(const QString &role)
{
    if (!deviceEditable()) return;
    const auto policy = ProjectMode::uiPolicy(projectMode());
    if ((role != "remote" && role != "backend") || policy.masterStationPointMatch
        || (role == "backend" && !policy.channel61850)) return;
    int count = 0;
    for (const auto &entry : m_devices) if (entry.toMap().value("role") == role) ++count;
    if ((role == "remote" && policy.channel104 && count >= policy.max104Channels) || m_devices.size() >= 32) return;
    m_devices.append(QVariantMap{{"id", QUuid::createUuid().toString(QUuid::WithoutBraces)},
        {"role", role}, {"enabled", true}, {"localMask", QStringLiteral("255.255.255.0")},
        {"clientMask", QStringLiteral("255.255.255.0")}});
    projectDevices(); emit devicesChanged(); emit changed();
}

void NetworkPageState::removeDevice(const QString &id)
{
    if (!deviceEditable()) return;
    for (int i = 0; i < m_devices.size(); ++i) {
        const auto row = m_devices.at(i).toMap();
        if (row.value("id").toString() != id) continue;
        int sameRole = 0;
        for (const auto &entry : m_devices) if (entry.toMap().value("role") == row.value("role")) ++sameRole;
        const auto policy = ProjectMode::uiPolicy(projectMode());
        if ((row.value("role") == "remote" || row.value("role") == "master") && sameRole <= 1
            && !policy.sequenceForwarding) return;
        if (policy.sequenceForwarding && m_devices.size() <= 1) return;
        m_devices.removeAt(i);
        m_channelErrors.fill({}); m_lastTx.fill({}); m_lastRx.fill({});
        projectDevices(); emit devicesChanged(); emit changed(); return;
    }
}

void NetworkPageState::setCurrentDevice(const QString &id)
{
    if (!deviceEditable() || m_currentDeviceId == id) return;
    const auto role = currentDeviceRole(projectMode());
    for (const auto &entry : m_devices) {
        const auto row = entry.toMap();
        if (row.value("id").toString() == id && canBeCurrentDevice(row, role)) {
            m_currentDeviceId = id; projectDevices(); emit devicesChanged(); emit changed(); return;
        }
    }
}

void NetworkPageState::setDeviceField(const QString &id, const QString &key, const QVariant &value)
{ updateDeviceField(id, key, value, true); }

void NetworkPageState::setDeviceFieldDraft(const QString &id, const QString &key, const QString &value)
{
    static const QSet<QString> addressFields{"ip104", "ip", "ipB", "localIp", "localMask", "gateway", "clientIp", "clientMask", "clientGateway", "sntpIp"};
    if (addressFields.contains(key)) updateDeviceField(id, key, value, false);
}

void NetworkPageState::updateDeviceField(const QString &id, const QString &key, const QVariant &value, bool notify)
{
    static const QSet<QString> fields{"enabled", "ip104", "ip", "ipB", "directInterface", "localIp", "localMask",
        "gateway", "clientCard", "clientIp", "clientMask", "clientGateway", "sntpSide", "sntpIp", "sntpCard", "iedCarrier"};
    if (!fields.contains(key)) return;
    for (int i = 0; i < m_devices.size(); ++i) {
        auto row = m_devices.at(i).toMap();
        if (row.value("id").toString() != id) continue;
        const auto displayed = devices().value(i).toMap();
        if (!deviceEditable() && !(key == "ip104" && canEditChannel(displayed.value("channelIndex").toInt()))) return;
        row.insert(key, key == "enabled" || key == "iedCarrier" ? QVariant(value.toBool()) : QVariant(value.toString().trimmed()));
        if (key == "iedCarrier" && value.toBool()) {
            for (int other = 0; other < m_devices.size(); ++other) {
                if (other == i) continue;
                auto candidate = m_devices.at(other).toMap();
                candidate.insert("iedCarrier", false); m_devices[other] = candidate;
            }
        }
        if (key == "clientCard") {
            for (const auto &entry : m_interfaces) {
                const auto card = entry.toMap();
                if (card.value("name").toString() != value.toString()) continue;
                row.insert("clientIp", card.value("ip"));
                row.insert("clientMask", card.value("mask").toString().isEmpty() ? QStringLiteral("255.255.255.0") : card.value("mask"));
                break;
            }
        }
        m_devices[i] = row;
        projectDevices(notify);
        if (notify) {
            emit devicesChanged();
            if (key == "directInterface" || key == "clientCard" || key == "clientIp" || key == "clientMask" || key == "clientGateway"
                || key == "localIp" || key == "localMask" || key == "gateway")
                emit fieldsChanged();
            else emit changed();
        }
        return;
    }
}

QVariantMap NetworkPageState::configurationDraft() const
{
    return {{"fields", fields()}, {"selectedIeds", m_selectedIeds}};
}

bool NetworkPageState::applyConfigurationDraft(const QVariantMap &draft)
{
    if (!deviceEditable()) return false;
    const auto proposed = draft.value("fields").toMap();
    bool portOk, addressOk, sizeOk, timeoutOk, offsetOk, formatOk;
    const int port = proposed.value("port104", m_config.client.remotePort).toString().toInt(&portOk);
    const int address = proposed.value("asdu", m_config.client.asdu).toString().toInt(&addressOk);
    const int size = proposed.value("commonAddressSize", m_config.client.commonAddressSize).toString().toInt(&sizeOk);
    const int timeout = proposed.value("timeout", m_config.client.timeout).toString().toInt(&timeoutOk);
    const int offset = proposed.value("receiveIoaOffset", m_config.client.receiveIoaOffset).toString().toInt(&offsetOk);
    const int format = proposed.value("format", m_config.client.scoFormat).toString().toInt(&formatOk);
    if (channel104Supported() && (!portOk || !addressOk || !sizeOk || !timeoutOk || !offsetOk || !formatOk
        || port < 1 || port > 65535 || address < 1 || address > (size == 1 ? 254 : 65535)
        || (size != 1 && size != 2) || timeout < 100 || timeout > 60000 || offset < -0xffffff || offset > 0xffffff
        || format < 0 || format > 2)) return false;
    QStringList selected;
    if (draft.contains("selectedIeds") && serverSupported()) {
        selected = draft.value("selectedIeds").toStringList();
        QSet<QString> known;
        for (const auto &ied : m_config.ieds) known.insert(ied.value("name").toString());
        for (const auto &name : selected) if (!known.contains(name)) return false;
    }
    if (serverSupported() && !m_receivers.directLink) {
        if (proposed.contains("mask") && !addressInputError(QStringLiteral("mask"), proposed.value("mask").toString()).isEmpty()) return false;
        if (m_config.server.dualNetworkEnabled && proposed.contains("maskB")
            && !addressInputError(QStringLiteral("mask"), proposed.value("maskB").toString()).isEmpty()) return false;
    }
    m_settingsPreviousConfig = m_config;
    m_settingsPreviousIeds = m_selectedIeds;
    m_settingsPreviousErrors = m_channelErrors;
    m_settingsPreviousTx = m_lastTx;
    m_settingsPreviousRx = m_lastRx;
    m_settingsSaveGeneration = m_generation;
    const QStringList keys{"port104", "asdu", "commonAddressSize", "timeout", "format", "receiveIoaOffset", "mask", "maskB"};
    for (const auto &key : keys) if (proposed.contains(key)) updateField(key, proposed.value(key), false);
    if (draft.contains("selectedIeds") && serverSupported()) {
        m_selectedIeds = selected;
        refreshIedRows();
    }
    const bool includeServer = serverSupported();
    const auto receiverNetwork = includeServer ? receiverNetworkForSave() : QString{};
    m_config.server.selectedIeds = m_selectedIeds.isEmpty()
        ? QStringList{Iec61850DualNetworkPolicy::noIedSelectedSentinel()} : m_selectedIeds;
    if (includeServer) m_config.server.receiverNetworkJson = receiverNetwork;
    serializeDevices();
    const auto copy = m_config;
    m_busy = true;
    m_settingsSaver.setFuture(QtConcurrent::run([copy, includeServer] {
        return ChannelConfigRepository::saveUnified(copy.directory, copy.client, copy.server, includeServer);
    }));
    emit changed();
    return true;
}
void NetworkPageState::refreshInterfaces()
{
    if (busy() || activeServer()) return;
    QVariantList connected, unknown, disconnected;
    for (const auto &info : NetworkInterfaceQuery::physicalInterfaces(m_interfaceReader())) {
        const bool hasLink = info.linkState == NetworkLinkState::Connected;
        const bool noLink = info.linkState == NetworkLinkState::Disconnected;
        const QString status = hasLink ? QStringLiteral("已连接")
            : noLink ? QStringLiteral("未连接或未启用") : QStringLiteral("状态未知");
        const QString address = info.ip.isEmpty() ? QStringLiteral("无 IPv4") : info.ip;
        const QVariantMap row{{"name", info.name}, {"title", info.name + QStringLiteral(" · ") + status + QStringLiteral(" · ") + address},
                              {"linkState", hasLink ? QStringLiteral("connected") : noLink ? QStringLiteral("disconnected") : QStringLiteral("unknown")},
                              {"ip", info.ip}, {"mask", info.netmask}, {"gateway", info.gateway}};
        (hasLink ? connected : noLink ? disconnected : unknown).append(row);
    }
    QVariantList interfaces = connected + unknown + disconnected;
    if (m_interfaces != interfaces) {
        m_interfaces = std::move(interfaces);
        emit interfacesChanged();
    }
    refreshRecovery();
}
void NetworkPageState::refreshRecovery()
{
    if (m_busy || m_network.busy()) return;
    m_recovery = m_recoveryReader();
    emit changed();
}
QString NetworkPageState::addressInputError(const QString &kind, const QString &text) const
{
    if (kind == QLatin1String("clientGateway") && text.trimmed().isEmpty()) return {};
    if (kind == QLatin1String("mask"))
        return Iec61850NetworkValidation::validateSubnetMask(text, QStringLiteral("子网掩码"));
    const QString label = kind == QLatin1String("104")
        ? (projectMode() == QLatin1String(ProjectMode::kMasterStationPointMatch)
            ? QStringLiteral("主站对点模块 IP") : QStringLiteral("通信网关机 / 远动机 IP"))
        : kind == QLatin1String("clientIp") ? QStringLiteral("104 本机 IP")
        : kind == QLatin1String("clientGateway") ? QStringLiteral("默认网关")
        : kind == QLatin1String("ip") ? QStringLiteral("服务地址")
        : kind == QLatin1String("sntpIp") ? QStringLiteral("对时 IP")
        : kind == QLatin1String("receiver") ? QStringLiteral("接收设备 IP") : QString();
    if (label.isEmpty()) return {};
    return Iec61850NetworkValidation::validateClientAddress(text, label, true, kind == QLatin1String("104"));
}
