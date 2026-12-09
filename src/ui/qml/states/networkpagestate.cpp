#include "networkpagestate.h"
#include "importpagestate.h"
#include "simulationpagestate.h"
#include "platform/network/common/networkinterfacequery.h"
#include "pointmatch/common/core/projectmode.h"
#include "platform/network/common/iec61850dualnetworkpolicy.h"
#include "platform/network/common/iec61850networkvalidation.h"
#include "simulation/iec61850triage.h"
#include <QClipboard>
#include <QGuiApplication>
#include "logging/communication/communicationlogcopytext.h"
#include <QtConcurrentRun>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QNetworkInterface>
#include <QSet>
#include <algorithm>
#include <QTimer>
#include <QUuid>
#ifdef Q_OS_UNIX
#include <unistd.h>
#endif

using Client104 = PowerComm::Iec104::Iec104Client;
using Server61850 = PowerComm::Iec61850::Iec61850Server;

namespace {
QString staticNetworkField(const Iec61850NetworkSettings &settings)
{
    using Validation = Iec61850NetworkValidation;
    if (settings.netcard.trimmed().isEmpty()) return QStringLiteral("card");
    if (!Validation::validateClientAddress(settings.ip, {}, true).isEmpty()) return QStringLiteral("ip");
    if (!Validation::validateSubnetMask(settings.mask, {}).isEmpty()) return QStringLiteral("mask");
    if (!settings.gateway.trimmed().isEmpty()) {
        if (!Validation::validateClientAddress(settings.gateway, {}, true).isEmpty()
            || !Validation::isSameSubnet(settings.gateway, settings.ip, settings.mask)
            || settings.gateway.trimmed() == settings.ip.trimmed()
            || Validation::isSubnetBroadcast(settings.gateway, settings.ip, settings.mask))
            return QStringLiteral("gateway");
    }
    return QStringLiteral("ip");
}
QString staticNetworkControl(const QString &section, const QString &field, const QString &suffix = {})
{
    return QStringLiteral("%1_network_%2_%3%4").arg(field == QLatin1String("card")
        ? QStringLiteral("cmb") : QStringLiteral("le"), section, field, suffix);
}
bool matchesMmsAssociation(const QVariantMap &session, const PowerComm::Iec61850::AssociationInfo &association)
{
    const auto matches = [&session](const char *key, const QString &value) {
        return value.isEmpty() || session.value(QString::fromLatin1(key)).toString() == value;
    };
    return !session.isEmpty() && matches("ied", association.iedName)
        && matches("leg", association.networkLeg) && matches("accessPoint", association.accessPoint)
        && matches("remoteIp", association.remoteIp) && matches("localIp", association.localIp);
}
QString mmsErrorDetail(const PowerComm::Error &error)
{
    static const char *const domains[] = {"None", "Common", "Data", "Iec103", "Iec104", "Iec61850", "Goose", "TimeSync", "Modbus"};
    static const char *const codes[] = {"None", "InvalidArgument", "NotFound", "IoError", "ParseError", "ValidationError",
                                       "InvalidState", "Timeout", "ConnectionFailed", "ConnectionClosed", "ProtocolError",
                                       "Unsupported", "Cancelled", "InternalError"};
    const int domain = int(error.domain);
    const int code = int(error.code);
    const QString domainName = domain >= 0 && domain < int(sizeof(domains) / sizeof(domains[0]))
        ? QString::fromLatin1(domains[domain]) : QStringLiteral("Unknown");
    const QString codeName = code >= 0 && code < int(sizeof(codes) / sizeof(codes[0]))
        ? QString::fromLatin1(codes[code]) : QStringLiteral("Unknown");
    QString detail = QStringLiteral("%1\n错误域：%2 (%3)\n错误码：%4 (%5)")
        .arg(error.message, domainName, QString::number(domain), codeName, QString::number(code));
    if (!error.context.isEmpty())
        detail += QStringLiteral("\n错误上下文：%1").arg(CommunicationLogText::metadataValueText(error.context));
    return detail;
}

QVariantMap mmsErrorMetadata(const PowerComm::Error &error)
{
    return {{QStringLiteral("errorDomain"), int(error.domain)}, {QStringLiteral("errorCode"), int(error.code)},
            {QStringLiteral("errorContext"), error.context}};
}

QVector<PowerComm::Iec61850::IedNetworkBinding> mmsBindings(const ChannelConfigSnapshot &config,
                                                               const QStringList &selectedIeds)
{
    const auto &server = config.server;
    QVector<PowerComm::Iec61850::IedNetworkBinding> bindings;
    const QSet<QString> selected(selectedIeds.cbegin(), selectedIeds.cend());
    for (const auto &ied : config.ieds) {
        const QString name = ied.value("name").toString();
        if (!selected.contains(name)) continue;
        const QString ap = ied.value("access_point").toString();
        const QString a = ied.value("ip").toString();
        const QString b = ied.value("ip_b").toString();
        if ((server.dualNetworkEnabled || server.netType != "B") && !a.isEmpty()) bindings.append({a, name, "A", ap});
        if ((server.dualNetworkEnabled || server.netType == "B") && !b.isEmpty()) bindings.append({b, name, "B", ap});
    }
    return bindings;
}

QString mmsStartupDetail(int port, const QVector<PowerComm::Iec61850::IedNetworkBinding> &bindings)
{
    QStringList bindingLines;
    for (const auto &binding : bindings) {
        bindingLines.append(QStringLiteral("IED %1 / AP %2 / %3网 / 服务 IP %4")
            .arg(binding.iedName, binding.accessPoint.isEmpty() ? QStringLiteral("未指定") : binding.accessPoint,
                 binding.networkLeg, binding.serviceIp));
    }
    return QStringLiteral("监听配置：0.0.0.0:%1\nIED 服务地址配置：\n%2\n配置不代表地址可达或对端已连接。")
        .arg(port).arg(bindingLines.join(QLatin1Char('\n')));
}

constexpr bool directLinkSupported()
{
    return true;
}

QVector<NetworkInterfaceInfo> readNetworkInterfaces()
{
    QVector<NetworkInterfaceInfo> interfaces;
    for (const auto &card : QNetworkInterface::allInterfaces()) {
        if (card.flags().testFlag(QNetworkInterface::IsLoopBack)
            || NetworkInterfaceQuery::isVirtualInterfaceName(card.name())
            || NetworkInterfaceQuery::isVirtualInterfaceName(card.humanReadableName())) continue;
        NetworkInterfaceInfo info;
        info.name = card.name();
        for (const auto &address : card.addressEntries()) {
            if (address.ip().protocol() != QAbstractSocket::IPv4Protocol) continue;
            const NetworkIpv4Address entry{address.ip().toString(), address.netmask().toString()};
            info.ipv4Entries.append(entry);
            if (info.ip.isEmpty()) {
                info.ip = entry.ip;
                info.netmask = entry.netmask;
            }
        }
        const auto systemInfo = NetworkInterfaceQuery::find(info.name);
        info.gateway = systemInfo.gateway;
        info.linkState = systemInfo.linkState;
        interfaces.append(info);
    }
    return interfaces;
}
} // namespace

NetworkPageState::NetworkPageState(ImportPageState *imports, RecoveryReader recoveryReader,
                                 QmlNetworkOperation::Launcher launcher, InterfaceReader interfaceReader)
    : QObject(imports), m_imports(imports), m_iedModel(this), m_iedFilter(this), m_clientNetwork(this, launcher), m_network(this, launcher), m_timeSync(this, std::move(launcher)),
      m_recoveryReader(recoveryReader ? std::move(recoveryReader) : RecoveryReader(ManagedNetworkRecovery::read)),
      m_interfaceReader(interfaceReader ? std::move(interfaceReader) : InterfaceReader(readNetworkInterfaces))
{
    connect(m_communication.logs(), &CommunicationLogController::exportingChanged, this, &NetworkPageState::changed);
    m_mmsLogs.setProtocolDisplayName(QStringLiteral("IEC 61850 通信事件"));
    connect(&m_mmsLogs, &CommunicationLogController::exportingChanged, this, &NetworkPageState::changed);
    connect(&m_mmsLogs, &CommunicationLogController::countsChanged, this, &NetworkPageState::accessDetailsChanged);
    connect(&m_mmsLogs, &CommunicationLogController::pendingStateChanged, this, &NetworkPageState::accessDetailsChanged);
    m_mmsSummaryTimer.setInterval(30000);
    connect(&m_mmsSummaryTimer, &QTimer::timeout, this, [this] {
        for (const auto id : m_sessions.keys()) logMmsReportSummary(id);
    });
    m_mmsSummaryTimer.start();
    m_iedFilter.setSourceModel(&m_iedModel);
    m_iedFilter.setFilterRole(NetworkIedModel::SearchARole);
    m_iedFilter.setFilterCaseSensitivity(Qt::CaseInsensitive);
    connect(this, &NetworkPageState::changed, this, &NetworkPageState::fieldsChanged);
    connect(this, &NetworkPageState::changed, this, &NetworkPageState::advanceStartup, Qt::QueuedConnection);
    connect(this, &NetworkPageState::changed, this, &NetworkPageState::settleChannelOperation, Qt::QueuedConnection);
    connect(this, &NetworkPageState::changed, this, &NetworkPageState::canStopServicesChanged);
    connect(this, &NetworkPageState::changed, this, &NetworkPageState::channelDiagnosticsChanged);
    connect(this, &NetworkPageState::changed, this, &NetworkPageState::accessDetailsChanged);
    connect(this, &NetworkPageState::iedsChanged, this, &NetworkPageState::accessDetailsChanged);
    connect(this, &NetworkPageState::sessionsChanged, this, &NetworkPageState::accessDetailsChanged);
    connect(this, &NetworkPageState::servicesStopRequested, this, [this] {
        m_masterReconnectEligible = false;
        for (auto *client : m_clients) if (client) client->setAutoReconnect(false);
    });
    connect(imports, &ImportPageState::busyChanged, this, &NetworkPageState::canStopServicesChanged);
    connect(this, &NetworkPageState::serviceStartupAborted, this, [this] {
        if (!active104() && !activeServer() && m_timeSyncActive) {
            m_timeSync.stopTimeSync();
            m_clientNetwork.stopTimeSync();
            m_timeSyncActive = false;
        }
        if (!startupInProgress()) return;
        m_startupFailed = true;
        m_editFailedConfiguration = false;
        m_startupStatus = QStringLiteral("通道尚未全部就绪");
        m_startupDetail = m_message;
        // A server failure must not dispatch the following 104 stage.
        if (m_startupStage == StartupStage::Server) m_startupStage = StartupStage::Idle;
    });
    connect(imports->accounts(), &AccountState::changed, this, [this] {
        if (startupInProgress() && !canOperate()) {
            cancelStartupOperation();
        }
        emit changed();
    });
    connect(imports, &ImportPageState::busyChanged, this, [this]{
        const bool frozen=parametersFrozen();if(frozen==m_lastFrozen)return;
        m_lastFrozen=frozen;emit changed();
    });
    connect(imports, &ImportPageState::projectChanged, this, &NetworkPageState::reload);
    connect(&m_loader, &QFutureWatcher<ChannelConfigSnapshot>::finished, this, [this] {
        m_loading = false;
        if (m_loadGeneration != m_generation) { reload(); return; }
        const auto snapshot = m_loader.result();
        if (snapshot.directory == m_imports->projectDirectory()) {
            applySnapshot(snapshot);
            refreshIedRows();
            emit receiversChanged();
        }
        emit changed();
        if (!m_ready && !m_message.isEmpty())
            emit networkOperationFailed(QStringLiteral("通道配置加载失败"), m_message);
    });
    connect(&m_saver, &QFutureWatcher<QString>::finished, this, [this] {
        m_busy = false;
        const auto error = m_saver.result();
        if (error.isEmpty()) emit configurationSaved();
        if (m_cancelingStartup) { emit changed(); return; }
        if (!error.isEmpty()) {
            setMessage(m_saveServer, error);
            if (m_saveStartup) {
                cancelStartup(); m_startupFailed = true; m_startupStatus = QStringLiteral("配置保存失败"); m_startupDetail = error;
                m_failedConfigurationTarget = m_saveServer ? QStringLiteral("settings:1") : QStringLiteral("settings:0");
            }
            emit serviceStartupAborted(); emit changed();
            emit networkOperationFailed(QStringLiteral("通道配置保存失败"), error);
            return;
        }
        if (m_saveStartup && (!startupInProgress() || !canOperate() || parametersFrozen())) {
            cancelStartup();
            m_startupStatus = QStringLiteral("本次建立已取消");
            m_startupDetail = QStringLiteral("配置已保存，本次未启动新的服务。");
            emit serviceStartupAborted(); emit changed(); return;
        }
        if (m_saveServer) {
            m_preview = ReceiverNetworkPlanPolicy::preview(m_plan);
            const auto summaryEnd = m_preview.indexOf(QLatin1Char('\n'));
            m_preview.insert(summaryEnd < 0 ? m_preview.size() : summaryEnd,
                QStringLiteral("\n模拟 IED：%1 台").arg(m_selectedIeds.size()));
            if (m_sync.enabled) m_preview += QStringLiteral("\nSNTP：使用 %1 向 %2 校准系统时钟。").arg(m_sync.interfaceName, m_sync.serverIp);
            setMessage(true, QStringLiteral("配置已保存，请确认应用网络并启动服务。"));
            if (m_saveStartup && m_plan.rebuildInterfaces && startupInProgress()) {
                // 一键建立已授权该方案；保存完成后直接进入网络事务。
                confirmNetwork(true);
            }
        } else {
            start104Network();
        }
        emit changed();
    });
    connect(&m_settingsSaver, &QFutureWatcher<QString>::finished, this, [this] {
        m_busy = false;
        const auto error = m_settingsSaver.result();
        if (m_settingsSaveGeneration != m_generation) {
            emit changed();
            emit settingsSaveFinished(QStringLiteral("工程已切换，请重新打开设置。"), true);
            return;
        }
        if (!error.isEmpty()) {
            m_config = m_settingsPreviousConfig;
            m_selectedIeds = m_settingsPreviousIeds;
            m_channelErrors = m_settingsPreviousErrors;
            m_lastTx = m_settingsPreviousTx;
            m_lastRx = m_settingsPreviousRx;
            refreshIedRows();
        }
        setLoadMessage(error.isEmpty() ? QStringLiteral("通道设置已保存。") : error);
        if (error.isEmpty()) emit configurationSaved();
        emit changed();
        emit settingsSaveFinished(error, false);
    });
    connect(&m_clientNetwork, &QmlNetworkOperation::combinedStageCompleted, this, [this](const QString &stage) {
        if (!m_combined104Only) return;
        if (stage == QLatin1String("104")) {
            m_combined104OnlyApplied = true;
            const auto &c = m_config.client;
            m_applied104 = NetworkStaticConfiguration::encode({c.netcard, c.ip, c.mask, c.gateway});
            m_applied104Batch = {};
            for (const auto &settings : clientNetworkSettings()) m_applied104Batch.append(NetworkStaticConfiguration::encode(settings));
        }
        const bool proceed = !m_cancelingStartup && (!m_saveStartup || startupInProgress()) && canOperate() && !parametersFrozen();
        m_clientNetwork.continueCombined(proceed);
        if (!proceed && !m_cancelingStartup && startupInProgress()) cancelStartupOperation();
    });
    connect(&m_clientNetwork, &QmlNetworkOperation::timeSyncStatus, this, [this](const QString &text) { m_timeSyncStatus = text; emit changed(); });
    connect(&m_clientNetwork, &QmlNetworkOperation::timeSyncStopped, this, [this] { m_timeSyncActive = false; emit changed(); });
    connect(&m_clientNetwork, &QmlNetworkOperation::finished, this, [this](bool ok, qintptr, const QString &text) {
        m_busy = false;
        const bool combinedOnly = m_combined104Only;
        const bool applied = m_combined104OnlyApplied;
        m_combined104Only = false;
        refreshRecovery();
        setMessage(false, text);
        if (m_cancelingStartup) { if (combinedOnly) m_clientNetwork.stopTimeSync(); emit changed(); return; }
        if (!ok) {
            if (!combinedOnly || !applied) { m_applied104 = {}; m_applied104Batch = {}; }
            const auto title = combinedOnly && applied ? QStringLiteral("SNTP 对时失败") : QStringLiteral("104 网络配置失败");
            cancelStartup(); m_startupFailed = true; m_startupStatus = title;
            m_startupDetail = text;
            m_failedConfigurationTarget = combinedOnly && applied ? QStringLiteral("le_network_device_sntp_ip") : QStringLiteral("settings:0");
            emit serviceStartupAborted(); emit changed();
            emit networkOperationFailed(title, text);
            return;
        }
        if (combinedOnly) m_timeSyncActive = true;
        const auto &c = m_config.client;
        m_applied104 = NetworkStaticConfiguration::encode({c.netcard, c.ip, c.mask, c.gateway});
        m_applied104Batch = {};
        for (const auto &settings : clientNetworkSettings()) m_applied104Batch.append(NetworkStaticConfiguration::encode(settings));
        if (m_saveStartup && m_startupStage == StartupStage::Network104 && m_startServerAfterNetwork) {
            startServerOrIndependentTimeSync();
        } else {
            start104ClientsOrTimeSync();
        }
        emit changed();
    });
    connect(&m_network, &QmlNetworkOperation::timeSyncStatus, this, [this](const QString &text) {
        m_timeSyncStatus = text; emit changed();
    });
    connect(&m_network, &QmlNetworkOperation::combinedStageCompleted, this, [this](const QString &stage) {
        if (!m_combinedStartup) return;
        if (stage == QLatin1String("104")) {
            m_combined104Applied = true;
            const auto &c = m_config.client;
            m_applied104 = NetworkStaticConfiguration::encode({c.netcard, c.ip, c.mask, c.gateway});
            m_applied104Batch = {};
            for (const auto &settings : clientNetworkSettings()) m_applied104Batch.append(NetworkStaticConfiguration::encode(settings));
        } else if (stage == QLatin1String("timesync")) m_combinedSyncPending = false;
        const bool proceed = !m_cancelingStartup && startupInProgress() && canOperate() && !parametersFrozen();
        if (proceed && !m_combinedSyncPending) m_startupStage = StartupStage::Server;
        m_network.continueCombined(proceed);
        if (!proceed && !m_cancelingStartup && startupInProgress()) cancelStartupOperation();
        emit changed();
    });
    connect(&m_timeSync, &QmlNetworkOperation::timeSyncStatus, this, [this](const QString &text) {
        m_timeSyncStatus = text; emit changed();
    });
    connect(&m_timeSync, &QmlNetworkOperation::timeSyncStopped, this, [this] {
        m_timeSyncActive = false; emit changed();
    });
    connect(&m_timeSync, &QmlNetworkOperation::finished, this, [this](bool ok, qintptr, const QString &text) {
        m_busy = false;
        if (m_cancelingStartup) { m_timeSync.stopTimeSync(); emit changed(); return; }
        if (!ok) {
            setMessage(false, text); cancelStartup(); m_startupFailed = true;
            m_startupStatus = QStringLiteral("SNTP 对时失败"); m_startupDetail = text;
            m_failedConfigurationTarget = QStringLiteral("le_network_device_sntp_ip");
            emit serviceStartupAborted(); emit changed();
            emit networkOperationFailed(QStringLiteral("SNTP 对时失败"), text);
            return;
        }
        m_timeSyncActive = true;
        if (m_saveStartup && m_startupStage == StartupStage::Network104 && m_startServerAfterNetwork) {
            m_startupStage = StartupStage::Server;
            save(true, true, true);
            emit changed(); return;
        }
        if (m_saveStartup) m_startupStage = StartupStage::Clients;
        connect104Clients(); emit changed();
    });
    connect(&m_network, &QmlNetworkOperation::finished, this, [this](bool ok, qintptr socket, const QString &text) {
        m_busy = false; setMessage(true, text);
        const bool combined = m_combinedStartup;
        const QString failureTitle = combined && !m_combined104Applied ? QStringLiteral("104 网络配置失败")
            : combined && m_combinedSyncPending ? QStringLiteral("SNTP 对时失败") : QStringLiteral("61850 网络配置失败");
        m_combinedStartup = false; m_combinedSyncPending = false;
        if (m_cancelingStartup) {
#ifdef Q_OS_UNIX
            if (socket >= 0) ::close(int(socket));
#endif
            m_serverStarting = false;
            m_network.stopTimeSync();
            refreshRecovery(); emit changed(); return;
        }
        if (!ok && !m_restore)
            m_failedConfigurationTarget = combined && !m_combined104Applied ? QStringLiteral("settings:0")
                : failureTitle == QLatin1String("SNTP 对时失败") ? QStringLiteral("le_network_device_sntp_ip") : QStringLiteral("settings:1");
        if (combined && !ok) {
            if (!m_combined104Applied) { m_applied104 = {}; m_applied104Batch = {}; }
            cancelStartup(); m_startupFailed = true;
            m_startupStatus = failureTitle; m_startupDetail = text;
            if (failureTitle != QLatin1String("61850 网络配置失败")) setMessage(false, text);
        }
        m_serverStartupFailed = !ok && !m_restore;
        if (!ok && !m_restore)
            logMmsEvent({}, QStringLiteral("service"), QStringLiteral("服务"), QStringLiteral("网络准备失败，服务未启动"), text, QStringLiteral("error"), {}, QStringLiteral("本机网络准备"));
        if (ok && !m_restore) { if (combined) m_startupStage = StartupStage::Server; launchServer(socket); }
        else if (!ok) { m_serverStarting = false; m_serverStatus = m_restore ? QStringLiteral("临时网络清理失败 · 请检查详情") : QStringLiteral("网络未就绪 · 未启动服务"); emit serviceStartupAborted(); }
        else { m_serverStarting = false; m_serverStatus = QStringLiteral("服务端已停止 · 临时网络已清理"); }
        refreshRecovery();
        emit changed();
        if (!ok) emit networkOperationFailed(m_restore ? QStringLiteral("网络清理失败") : failureTitle, text);
    });
    refreshInterfaces();
}
void NetworkPageState::connect104Clients()
{
    const auto config = m_config.client;
    for (int i = 0; i < max104Channels(); ++i) {
        if (!config.channels.at(i).enabled) continue;
        if (!m_clients[i]) {
            auto *client = new Client104(this); m_clients[i] = client;
            m_communication.attachClient(i, client);
            client->setAutoReconnect(false);
            connect(client, &Client104::initializationComplete, this, [this,i] {
                if (i == m_config.client.activeChannel && m_clients[i]->isConnected()) emit currentInitializationComplete();
            });
            // Include handshake and disconnect diagnostics; these arrive outside Connected.
            connect(client, &Client104::frameSent, this, [this, i](const QByteArray &raw) {
                if (i == m_config.client.activeChannel) emit currentFrame(raw, true);
            });
            connect(client, &Client104::frameReceived, this, [this, i](const QByteArray &raw) {
                if (i == m_config.client.activeChannel) emit currentFrame(raw, false);
            });
            connect(client, &Client104::frameObservedDetailed, this,
                    [this, i](const PowerComm::Iec104::FrameObservation &frame) {
                if (m_clients[i]->state() == Client104::Disconnected) return;
                (frame.sent ? m_lastTx[i] : m_lastRx[i]) = frame.observedAtUtc;
                scheduleChannelDiagnostics();
            });
            connect(client, &Client104::eventOccurred, this, [this, i](const QString &event) {
                if (i == m_config.client.activeChannel) emit currentEvent(event);
            });
            connect(client, &Client104::stateChanged, this, [this, i](Client104::ConnState state) {
                if (state == Client104::Connecting && m_clients[i]->autoReconnect())
                    m_communication.startAttempt(i, QStringLiteral("%1:%2").arg(m_config.client.channels.at(i).remoteIp).arg(m_config.client.remotePort));
                if (state == Client104::Disconnected || state == Client104::Connecting) {
                    m_lastTx[i] = {}; m_lastRx[i] = {};
                }
                if (state != Client104::Connected) m_connectedAt[i] = {};
                else if (!m_connectedAt[i].isValid()) m_connectedAt[i] = QDateTime::currentDateTime();
                if (state == Client104::Connected) {
                    m_channelErrors[i].clear();
                    if (m_masterReconnectEligible) m_clients[i]->setAutoReconnect(true);
                }
                if (state == Client104::Disconnected) {
                    if (m_clients[i]->autoReconnect()) {
                        m_channelErrors[i] = QStringLiteral("连接已断开，正在自动重连");
                        setMessage(false, m_channelErrors[i]);
                    }
                    if (m_startupStage == StartupStage::Clients && m_config.client.channels.value(i).enabled) {
                        if (m_channelErrors[i].isEmpty()) m_channelErrors[i] = QStringLiteral("连接已断开");
                        setMessage(false, QStringLiteral("104 通道 %1：%2").arg(i + 1).arg(m_channelErrors[i]));
                    }
                    emit serviceStartupAborted();
                }
                emit changed();
            });
            connect(client, &Client104::errorOccurred, this, [this, i](const PowerComm::Error &error) {
                if (!m_clients[i]->isConnected()) {
                    m_channelErrors[i] = error.message;
                    const auto target = error.context.value(QStringLiteral("ip")).toString();
                    if (!target.isEmpty()) m_channelErrors[i].prepend(QStringLiteral("%1:%2 · ")
                        .arg(target).arg(error.context.value(QStringLiteral("port")).toInt()));
                }
                setMessage(false, QStringLiteral("104 通道 %1：%2").arg(i + 1).arg(error.message)); emit serviceStartupAborted(); emit changed();
            });
            connect(client, &Client104::yxDataReceived, this, [this, i](quint32 ioa, bool value, quint8 quality, const QDateTime &ts) {
                if (m_clients[i]->isConnected()) emit channelYx(i, ioa, value, quality, ts);
                if (i == m_config.client.activeChannel && m_clients[i]->isConnected()) emit currentYx(ioa, value, quality, ts);
            });
            connect(client, &Client104::ycDataReceived, this, [this, i](quint32 ioa, float value, quint8 quality, const QDateTime &ts) {
                if (m_clients[i]->isConnected()) emit channelYc(i, ioa, value, quality, ts);
                if (i == m_config.client.activeChannel && m_clients[i]->isConnected()) emit currentYc(ioa, value, quality, ts);
            });
            connect(client, &Client104::generalInterrogationFinished, this, [this,i](quint64 id,const PowerComm::Error &error) {
                emit channelInterrogationFinished(i,id,!error.isError(),error.message);
            });
            connect(client, &Client104::pointSampleReceived, this, [this, i](const PowerComm::Iec104::PointSample &sample) {
                const auto receivedAt = QDateTime::currentDateTime();
                if (m_clients[i]->isConnected()) {
                    emit channelSampleWithReceipt(i, sample, receivedAt);
                    emit channelSample(i,sample);
                }
                if (i == m_config.client.activeChannel && m_clients[i]->isConnected()) {
                    emit currentSampleWithReceipt(sample, receivedAt);
                    emit currentSample(sample);
                }
            });
        }
        auto *client = m_clients[i];
        if (client->isConnected()) continue;
        m_masterReconnectEligible = projectMode() == QLatin1String(ProjectMode::kMasterStationPointMatch);
        m_channelErrors[i].clear();
        m_lastTx[i] = {}; m_lastRx[i] = {};
        QString localIp = config.ip;
        if (m_receivers.directLink) {
            for (const auto &entry : devices()) {
                const auto row = entry.toMap();
                if (row.value("channelIndex").toInt() == i) { localIp = row.value("clientIp").toString(); break; }
            }
        }
        client->setLocalAddress(localIp); client->setAsduAddr(quint16(config.asdu));
        if (!client->setCommonAddressSize(config.commonAddressSize)) {
            cancelStartup();
            setMessage(false, QStringLiteral("设置 104 公共地址长度失败。"));
            emit serviceStartupAborted(); emit changed(); return;
        }
        client->setCommandTimeoutMs(config.timeout);
        client->setCommandFormat(static_cast<Client104::CommandFormat>(config.scoFormat));
        m_communication.startAttempt(i, QStringLiteral("%1:%2").arg(config.channels.at(i).remoteIp).arg(config.remotePort));
        client->connectTo(config.channels.at(i).remoteIp, config.remotePort);
    }
    setMessage(false, QStringLiteral("配置已保存，正在连接启用的通道。"));

}
QString NetworkPageState::availableTimeSyncSide(const QString &side) const
{
    if (side == QLatin1String("uplink") && channel104Supported() && !ProjectMode::uiPolicy(projectMode()).masterStationPointMatch)
        return side;
    if (serverSupported() && (side == QLatin1String("downlink") || side == QLatin1String("downlinkB")))
        return m_config.server.dualNetworkEnabled ? side : QStringLiteral("downlink");
    return QStringLiteral("other");
}

QString NetworkPageState::resolveTimeSync(Iec61850TimeSyncConfig *config) const
{
    if (!config) return QStringLiteral("对时配置不可用。");
    *config = {Iec61850TimeSyncConfigPolicy::isEnabledMode(m_config.server.timeSync),
               m_config.server.sntpServer, m_config.server.sntpInterface};
    if (!config->enabled) return {};
    QVariantMap remote;
    for (const auto &entry : m_devices) {
        const auto row = entry.toMap();
        if (row.value("role") != "remote" || !row.value("enabled").toBool()) continue;
        if (remote.isEmpty() || row.value("id").toString() == m_currentDeviceId) remote = row;
    }
    if (m_sntpSide != "other") {
        if (remote.isEmpty()) return QStringLiteral("请选择启用的对时远动机。");
        if (m_sntpSide == "uplink") {
            if (!channel104Supported() || ProjectMode::uiPolicy(projectMode()).masterStationPointMatch)
                return QStringLiteral("当前远动机没有 104 上行地址。");
            config->serverIp = remote.value("ip104").toString();
            config->interfaceName = m_receivers.directLink ? remote.value("clientCard").toString() : m_config.client.netcard;
        } else {
            if (!serverSupported() || (m_sntpSide == "downlinkB" && !m_config.server.dualNetworkEnabled))
                return QStringLiteral("所选对时网络不可用。");
            config->serverIp = remote.value(m_sntpSide == "downlinkB" ? "ipB" : "ip").toString();
            config->interfaceName = m_receivers.directLink ? remote.value("directInterface").toString()
                : m_sntpSide == "downlinkB" ? m_config.server.netcardB : m_config.server.netcard;
        }
    } else if (config->interfaceName.trimmed().isEmpty() && !m_receivers.directLink) {
        config->interfaceName = serverSupported() ? m_config.server.netcard : m_config.client.netcard;
    }
    return Iec61850TimeSyncConfigPolicy::validateInput(*config, true, {});
}

void NetworkPageState::start104ClientsOrTimeSync()
{
    Iec61850TimeSyncConfig sync;
    const auto error = resolveTimeSync(&sync);
    if (!error.isEmpty()) {
        setMessage(false, error); cancelStartup(); m_startupFailed = true;
        m_startupStatus = QStringLiteral("SNTP 对时失败"); m_startupDetail = error;
        emit serviceStartupAborted(); emit changed();
        emit networkOperationFailed(QStringLiteral("SNTP 对时失败"), error);
        return;
    }
    if (!serverSupported() && sync.enabled && !m_timeSyncActive) {
        m_busy = true;
        setMessage(false, QStringLiteral("正在启动 SNTP 对时…"));
        m_timeSync.startTimeSync(sync);
        emit changed(); return;
    }
    if (m_saveStartup) m_startupStage = StartupStage::Clients;
    connect104Clients();
}

bool NetworkPageState::requiresIndependentTimeSync() const
{
    if (!m_receivers.directLink || !channel104Supported() || !serverSupported()
        || !Iec61850TimeSyncConfigPolicy::isEnabledMode(m_config.server.timeSync)) return false;
    if (m_sntpSide == "uplink") return true;
    if (m_sntpSide != "other") return false;
    const auto selectedCard = m_config.server.sntpInterface.trimmed();
    if (selectedCard.isEmpty()) return false;
    for (const auto &network : clientNetworkSettings())
        if (network.netcard.trimmed() == selectedCard) return true;
    return false;
}

void NetworkPageState::startServerOrIndependentTimeSync()
{
    if (m_saveStartup && m_startServerAfterNetwork && requiresIndependentTimeSync() && !m_timeSyncActive) {
        m_startupStage = StartupStage::Server;
        save(true, true, true);
        return;
    }
    if (requiresIndependentTimeSync() && !m_timeSyncActive) {
        Iec61850TimeSyncConfig sync;
        const auto error = resolveTimeSync(&sync);
        if (!error.isEmpty()) {
            setMessage(false, error); cancelStartup(); m_startupFailed = true;
            m_startupStatus = QStringLiteral("SNTP 对时失败"); m_startupDetail = error;
            emit serviceStartupAborted(); emit changed();
            emit networkOperationFailed(QStringLiteral("SNTP 对时失败"), error);
            return;
        }
        m_busy = true;
        setMessage(false, QStringLiteral("正在启动 SNTP 对时…"));
        m_timeSync.startTimeSync(sync);
        return;
    }
    m_startupStage = StartupStage::Server;
    save(true, true, true);
}

QVector<NetworkStaticConfiguration::Settings> NetworkPageState::clientNetworkSettings() const
{
    QVector<NetworkStaticConfiguration::Settings> result;
    if (!m_receivers.directLink) {
        const auto &c = m_config.client;
        result.append({c.netcard, c.ip, c.mask, c.gateway});
        return result;
    }
    for (const auto &entry : devices()) {
        const auto row = entry.toMap();
        if (row.value("channelIndex").toInt() < 0 || !row.value("enabled").toBool()) continue;
        result.append({row.value("clientCard").toString(), row.value("clientIp").toString(),
                       row.value("clientMask").toString(), row.value("clientGateway").toString()});
    }
    return result;
}

void NetworkPageState::start104Network()
{
    const auto settings = clientNetworkSettings();
    QJsonArray request;
    for (const auto &item : settings) request.append(NetworkStaticConfiguration::encode(item));
    bool matchesRunningServer = activeServer() && !m_receivers.directLink && settings.size() == 1;
    if (matchesRunningServer) {
        matchesRunningServer = false;
        for (const auto &leg : m_plan.legs) {
            const auto &network = settings.first();
            if (leg.carrier == network.netcard && leg.addresses.contains(network.ip)
                && leg.mask == network.mask && leg.gateway == network.gateway) {
                matchesRunningServer = true; break;
            }
        }
    }
    bool appliedAddressPresent = !settings.isEmpty() && (request == m_applied104Batch || matchesRunningServer)
        && (activeServer() || active104());
    if (appliedAddressPresent) {
        const auto cards = NetworkInterfaceQuery::physicalInterfaces(m_interfaceReader());
        for (const auto &item : settings) {
            bool found = false;
            for (const auto &card : cards) {
                if (card.name != item.netcard || card.gateway != item.gateway) continue;
                if (card.ip == item.ip && card.netmask == item.mask) found = true;
                for (const auto &entry : card.ipv4Entries)
                    if (entry.ip == item.ip && entry.netmask == item.mask) found = true;
            }
            if (!found) { appliedAddressPresent = false; break; }
        }
    }
    if (appliedAddressPresent) {
        if (m_saveStartup && m_startupStage == StartupStage::Network104 && m_startServerAfterNetwork) {
            startServerOrIndependentTimeSync();
        } else {
            start104ClientsOrTimeSync();
        }
        return;
    }
    if (active104() || activeServer()) {
        setMessage(false, QStringLiteral("通信正在运行，请先断开通道，再应用 104 静态网络配置。"));
        cancelStartup(); m_startupFailed = true;
        m_startupStatus = QStringLiteral("104 网络配置失败"); m_startupDetail = m_clientMessage;
        emit serviceStartupAborted(); emit changed();
        emit networkOperationFailed(QStringLiteral("104 网络配置失败"), m_clientMessage);
        return;
    }
    m_busy = true;
    setMessage(false, QStringLiteral("正在应用 104 静态网络配置…"));
    if (!settings.isEmpty() && m_saveStartup && m_startServerAfterNetwork) {
        Iec61850TimeSyncConfig independentSync;
        if (requiresIndependentTimeSync()) {
            const auto error = resolveTimeSync(&independentSync);
            if (!error.isEmpty()) {
                m_busy = false; cancelStartup(); m_startupFailed = true;
                setMessage(false, error); emit serviceStartupAborted(); emit changed();
                emit networkOperationFailed(QStringLiteral("SNTP 对时失败"), error);
                return;
            }
        }
        m_combinedStartup = true; m_combined104Applied = false; m_combinedSyncPending = independentSync.enabled;
        m_restore = false; m_serverStartupFailed = false; m_serverStarting = true;
        m_mmsRunDirectory = m_imports->projectDirectory();
        logMmsEvent({}, QStringLiteral("service"), QStringLiteral("服务"), QStringLiteral("正在准备网络并启动服务"),
                    mmsStartupDetail(m_config.server.mmsPort, mmsBindings(m_config, m_selectedIeds)),
                    QStringLiteral("info"), {}, QStringLiteral("本机网络准备"));
        m_network.startCombined(settings, m_plan, m_sync, independentSync, quint16(m_config.server.mmsPort));
    }
    else if (!settings.isEmpty() && !serverSupported() && !m_timeSyncActive
             && Iec61850TimeSyncConfigPolicy::isEnabledMode(m_config.server.timeSync)) {
        Iec61850TimeSyncConfig sync;
        const auto error = resolveTimeSync(&sync);
        if (!error.isEmpty()) {
            m_busy = false; cancelStartup(); m_startupFailed = true;
            setMessage(false, error); emit serviceStartupAborted(); emit changed();
            emit networkOperationFailed(QStringLiteral("SNTP 对时失败"), error); return;
        }
        m_combined104Only = true; m_combined104OnlyApplied = false;
        m_clientNetwork.startCombined104(settings, sync);
    }
    else if (!settings.isEmpty()) m_clientNetwork.startStatic104Batch(settings);
    else {
        m_busy = false; setMessage(false, QStringLiteral("没有可用的 104 网络配置。"));
        cancelStartup(); m_startupFailed = true;
        m_startupStatus = QStringLiteral("104 网络配置失败"); m_startupDetail = m_clientMessage;
        emit serviceStartupAborted(); emit networkOperationFailed(QStringLiteral("104 网络配置失败"), m_clientMessage);
    }
    emit changed();
}
NetworkPageState::~NetworkPageState()
{
    m_loader.waitForFinished(); m_saver.waitForFinished(); m_settingsSaver.waitForFinished();
    m_communication.manualDisconnect();
    for (auto *client : m_clients) if (client) client->disconnect();
    if (m_server) m_server->shutdownAndWait(10000);
    m_network.stopTimeSync();
    m_timeSync.stopTimeSync();
    m_clientNetwork.stopTimeSync();
}
bool NetworkPageState::active104() const
{
    for (auto *client : m_clients) if (client && (client->state() != Client104::Disconnected || client->autoReconnect())) return true;
    return false;
}
bool NetworkPageState::activeServer() const { return m_server && m_server->state() != Server61850::Stopped; }
bool NetworkPageState::clientChannelsReady() const
{
    bool enabled = false;
    for (int i = 0; i < max104Channels(); ++i) {
        if (!m_config.client.channels.value(i).enabled) continue;
        enabled = true;
        if (!m_clients[i] || !m_clients[i]->isConnected()) return false;
    }
    return enabled;
}
bool NetworkPageState::clientsConnecting() const
{
    for (auto *client : m_clients) if (client && client->state() == Client104::Connecting) return true;
    return false;
}
bool NetworkPageState::startupFailed() const
{
    if (m_startupFailed || m_serverStartupFailed) return true;
    for (int i = 0; i < max104Channels(); ++i)
        if (m_config.client.channels.value(i).enabled && !m_channelErrors[i].isEmpty()
            && (!m_clients[i] || (!m_clients[i]->isConnected() && !m_clients[i]->autoReconnect()))) return true;
    return false;
}
QString NetworkPageState::channelConfigurationTarget(int channel) const
{
    const auto rows = devices();
    for (int index = 0; index < rows.size(); ++index)
        if (rows.at(index).toMap().value(QStringLiteral("channelIndex")).toInt() == channel)
            return QStringLiteral("le_network_device_104_%1").arg(index);
    return {};
}
QString NetworkPageState::failedConfigurationTarget() const
{
    // Prefer the stage that actually failed this attempt. Historical errors on
    // another protocol must not move the user away from the failed stage.
    if (!m_failedConfigurationTarget.isEmpty()) return m_failedConfigurationTarget;
    for (int i = 0; i < max104Channels(); ++i)
        if (m_config.client.channels.value(i).enabled && !m_channelErrors[i].isEmpty()
            && m_clients[i] && !m_clients[i]->isConnected() && !m_clients[i]->autoReconnect())
            return channelConfigurationTarget(i);
    return {};
}
QString NetworkPageState::startupStatus() const
{
    if (!m_ready) return QStringLiteral("正在加载通道配置");
    if (!m_preview.isEmpty()) return m_restore ? QStringLiteral("等待确认网络清理") : QStringLiteral("等待确认网络方案");
    if (startupInProgress()) return QStringLiteral("正在建立通道");
    if (servicesReady()) return QStringLiteral("所需通道已全部就绪");
    if (m_clients[0] && m_clients[0]->autoReconnect() && !m_clients[0]->isConnected()) return QStringLiteral("104 正在自动重连");
    if (m_startupStatus == QStringLiteral("所需通道已全部就绪")) return QStringLiteral("通道尚未全部就绪");
    return m_startupStatus;
}
QString NetworkPageState::startupDetail() const
{
    if (m_startupStage == StartupStage::Network104) return m_clientMessage;
    if (m_startupStage == StartupStage::Server) return m_serverMessage;
    if (m_startupStage == StartupStage::Clients && !m_startupFailed)
        return QStringLiteral("正在连接未就绪的 104 通道，已就绪的服务保持运行。");
    if (!m_ready && !m_message.isEmpty()) return m_message;
    if (m_clients[0] && m_clients[0]->autoReconnect() && !m_clients[0]->isConnected())
        return m_channelErrors[0].isEmpty() ? QStringLiteral("104 正在自动重连。") : m_channelErrors[0];
    if (!servicesReady() && m_startupStatus == QStringLiteral("所需通道已全部就绪"))
        return QStringLiteral("通信状态发生变化，请重新建立未就绪的通道。");
    return m_startupDetail;
}
bool NetworkPageState::canEditChannel(int index) const
{
    if (index < 0 || index >= max104Channels()) return false;
    if (editable(false)) return true;
    return m_editFailedConfiguration && canOperate() && m_ready && !parametersFrozen()
        && !busy() && !startupInProgress() && m_preview.isEmpty()
        && m_config.client.channels.value(index).enabled
        && (!m_clients[index] || (m_clients[index]->state() == Client104::Disconnected && !m_clients[index]->autoReconnect()));
}
void NetworkPageState::cancelStartup()
{
    m_startupStage = StartupStage::Idle;
    m_editFailedConfiguration = false;
}
void NetworkPageState::establishChannels()
{
#ifdef PMG_WINDOWS_DEMO
    m_startupFailed = true;
    m_startupStatus = QStringLiteral("Windows 演示版无法建立通道");
    m_startupDetail = QStringLiteral("演示版不支持网络配置、系统对时和真实通信。");
    emit serviceStartupAborted(); emit changed();
    return;
#endif
    if (!canOperate() || !m_ready || parametersFrozen() || busy() || startupInProgress() || m_cancelingStartup || m_stoppingServices
        || clientsConnecting() || !m_preview.isEmpty() || (!channel104Supported() && !serverSupported())) return;
    if (servicesReady()) { emit serviceStartupStarted(); emit changed(); return; }
    const bool startClient = channel104Supported() && !clientChannelsReady();
    const bool startMms = serverSupported() && (!m_server || !m_server->isRunning() || m_serverStartupFailed);
    if (startMms && activeServer()) return;
    m_invalidConfigurationTarget.clear();
    QString error = startClient ? validate104() : QString();
    bool serverError = false;
    if (error.isEmpty() && startMms) { error = prepareServer(); serverError = true; }
    if (!error.isEmpty()) {
        if (startupFailed()) m_failedConfigurationTarget = m_invalidConfigurationTarget;
        setMessage(serverError, error);
        m_startupStatus = QStringLiteral("请先完善通道配置");
        m_startupDetail = error;
        emit configurationInvalid(serverError); emit serviceStartupAborted(); emit changed(); return;
    }
    QStringList endpoints;
    for (int i = 0; i < max104Channels(); ++i)
        if (m_config.client.channels.value(i).enabled) endpoints << m_config.client.channels.at(i).remoteIp;
    const auto target = QStringLiteral("建立当前模式通道：104 %1；61850 网卡 %2，%3 台 IED")
        .arg(channel104Supported() ? endpoints.join(QStringLiteral("、")) : QStringLiteral("不需要"))
        .arg(serverSupported() && !m_plan.legs.isEmpty() ? m_plan.legs.first().carrier : QStringLiteral("不需要")).arg(m_selectedIeds.size());
    if (!m_imports->accounts()->authorize(this, "ESTABLISH_CHANNELS", target, [this]{ establishChannels(); })) return;
    m_editFailedConfiguration = false;
    m_startupFailed = false;
    m_failedConfigurationTarget.clear();
    m_startServerAfterNetwork = startMms;
    const bool syncBeforeServer = !startClient && startMms && requiresIndependentTimeSync();
    m_startupStage = startClient || syncBeforeServer ? StartupStage::Network104 : StartupStage::Server;
    emit serviceStartupStarted();
    if (syncBeforeServer) { m_saveStartup = true; startServerOrIndependentTimeSync(); }
    else save(!startClient, true, startMms);
}
void NetworkPageState::advanceStartup()
{
    if (!startupInProgress() || busy() || !m_preview.isEmpty()) return;
    if (!canOperate() || parametersFrozen()) { cancelStartup(); emit serviceStartupAborted(); emit changed(); return; }
    if (m_startupStage == StartupStage::Network104) return;
    if (m_startupStage == StartupStage::Server) {
        if (!m_server || !m_server->isRunning()) return;
        if (channel104Supported() && !clientChannelsReady()) {
            m_startupStage = StartupStage::Clients;
            connect104Clients(); return;
        }
    } else if (clientsConnecting()) return;
    const bool ready = servicesReady() && !m_startupFailed;
    m_startupStage = StartupStage::Idle;
    m_startupFailed = !ready;
    m_startupStatus = ready ? QStringLiteral("所需通道已全部就绪") : QStringLiteral("通道尚未全部就绪");
    m_startupDetail = ready ? QStringLiteral("全部就绪，可以进入数据模拟；对点任务由你主动开始。")
        : m_message + QStringLiteral(" 请检查配置后重试，已就绪的服务保持运行。");
    emit changed();
}
void NetworkPageState::editFailedConfiguration()
{
    if (!startupFailed() || !canOperate() || parametersFrozen() || busy() || startupInProgress()
        || clientsConnecting() || !m_preview.isEmpty()) return;
    m_editFailedConfiguration = true;
    m_startupDetail = QStringLiteral("修改未就绪服务的配置后重试，已连接的通道保持运行。");
    emit changed();
}
void NetworkPageState::stopAllServices()
{
    if (!canStopServices()) return;
    m_stoppingServices = true;
    m_stopDispatchFinished = false;
    emit changed();
    if (projectMode() == QLatin1String(ProjectMode::kStationRemoteCheck)) {
        if (parametersFrozen()) emit servicesStopRequested();
        else finishStopServices();
    } else { emit serviceStartupAborted(); emit servicesStopRequested(); }
}
void NetworkPageState::cancelEstablishChannels()
{
    if (!canOperate()) return;
    cancelStartupOperation();
}
void NetworkPageState::cancelStartupOperation()
{
    if (!startupInProgress() || m_cancelingStartup) return;
    m_cancelingStartup = true;
    m_masterReconnectEligible = false;
    cancelStartup();
    m_preview.clear();
    m_startupStatus = QStringLiteral("正在取消建立通道");
    m_startupDetail = QStringLiteral("等待已开始的操作收尾，未开始的阶段不会执行。");
    m_imports->accounts()->invalidate(this);
    if (m_combinedStartup) m_network.continueCombined(false);
    if (m_combined104Only) m_clientNetwork.continueCombined(false);
    emit serviceStartupAborted();
    for (auto *client : m_clients) if (client && client->state() == Client104::Connecting) client->disconnect();
    if (m_server && m_server->isRunning() && m_serverStarting) m_server->stopServer();
    if (!active104() && !activeServer()) { m_timeSync.stopTimeSync(); m_clientNetwork.stopTimeSync(); m_timeSyncActive = false; }
    emit changed();
}
void NetworkPageState::settleChannelOperation()
{
    if (m_cancelingStartup) {
        if (m_serverStarting && m_server && m_server->isRunning()) m_server->stopServer();
        if (!m_busy && !m_serverStarting && !clientsConnecting()) {
            m_cancelingStartup = false;
            m_startupStatus = QStringLiteral("本次建立已取消");
            m_startupDetail = QStringLiteral("未完成的连接已取消；已就绪的服务保持运行。静态网络操作可能已完成，请检查网卡配置。");
            emit changed();
        }
    }
    if (m_stoppingServices && m_stopDispatchFinished && !m_busy && !m_serverStarting && !active104() && !activeServer()) {
        m_stoppingServices = false;
        emit changed();
    }
}
bool NetworkPageState::servicesReady() const
{
    if (!m_ready || busy() || !m_preview.isEmpty() || !m_imports->hasProject()
        || !ProjectMode::isValid(projectMode())) return false;
    const auto policy = ProjectMode::uiPolicy(projectMode());
    if (policy.channel104) {
        if (!clientChannelsReady()) return false;
    }
    return !policy.channel61850 || (m_server && m_server->isRunning() && !m_serverStartupFailed);
}
bool NetworkPageState::hasConnectedMmsReceiver() const
{
    return projectMode() == QLatin1String(ProjectMode::kMasterStationPointMatch)
        ? !m_masterReceiverSessions.isEmpty() : !m_sessions.isEmpty();
}
QString NetworkPageState::serverConnectionStatus() const
{
    if (m_network.busy() && !m_restore) return QStringLiteral("启动中");
    if (m_server) {
        switch (m_server->state()) {
        case Server61850::Starting: return QStringLiteral("启动中");
        case Server61850::Stopping: return QStringLiteral("停止中");
        case Server61850::Running:
            if (projectMode() == QLatin1String(ProjectMode::kMasterStationPointMatch))
                return hasConnectedMmsReceiver() ? QStringLiteral("远动机已接入") : QStringLiteral("远动机未接入");
            return hasConnectedMmsReceiver() ? QStringLiteral("已连接") : QStringLiteral("未连接");
        case Server61850::Stopped: break;
        }
    }
    return m_serverStartupFailed ? QStringLiteral("启动失败") : QStringLiteral("未启动");
}
QString NetworkPageState::serverConnectionPhase() const
{
    if (m_network.busy() && !m_restore) return QStringLiteral("pending");
    if (m_server) {
        const auto state = m_server->state();
        if (state == Server61850::Starting || state == Server61850::Stopping)
            return QStringLiteral("pending");
        if (state == Server61850::Running)
            return hasConnectedMmsReceiver() ? QStringLiteral("connected") : QStringLiteral("neutral");
    }
    return m_serverStartupFailed ? QStringLiteral("failed") : QStringLiteral("neutral");
}
Client104 *NetworkPageState::currentClient() const { return m_clients.at(m_config.client.activeChannel); }
bool NetworkPageState::parametersFrozen() const { return m_imports->busy() || m_imports->pointMatchBusy(); }
QVariantList NetworkPageState::sessions() const
{
    QVariantList out;
    for(auto it=m_sessions.cbegin();it!=m_sessions.cend();++it){
        auto row=it.value();QStringList controls;QVariantList structuredControls;int enabled=0;
        const auto rcbs=m_reportControls.value(it.key());
        auto references=rcbs.keys(); references.sort();
        for(const auto &reference:references){
            const bool isEnabled=rcbs.value(reference);
            controls.append(reference+": "+(isEnabled?"RptEna=1":"RptEna=0"));
            structuredControls.append(QVariantMap{{"reference",reference},{"enabled",isEnabled}});
            if(isEnabled)++enabled;
        }
        row.insert("controls",controls.join(" · "));row.insert("enabledReports",enabled);
        row.insert("rcbs",structuredControls);row.insert("enabledRcbCount",enabled);out.append(row);
    }
    return out;
}
QVariantList NetworkPageState::mmsDiagnosticSessions() const
{
    auto result = m_mmsSessionHistory;
    for (const auto &entry : sessions()) {
        auto session = entry.toMap();
        session.insert(QStringLiteral("active"), true);
        result.append(session);
    }
    return result;
}
void NetworkPageState::archiveMmsSession(quint64 associationId, bool disconnectObserved)
{
    for (const auto &entry : sessions()) {
        auto session = entry.toMap();
        if (session.value(QStringLiteral("id")).toULongLong() != associationId) continue;
        session.insert(QStringLiteral("active"), false);
        session.insert(QStringLiteral("disconnectObserved"), disconnectObserved);
        session.insert(QStringLiteral("disconnectedAt"), QDateTime::currentDateTime().toString(Qt::ISODate));
        session.insert(QStringLiteral("updatedAt"), QDateTime::currentDateTime());
        session.insert(QStringLiteral("eventOmissions"), qulonglong(m_mmsLogs.omittedEventCount()));
        m_mmsSessionHistory.append(session);
        while (m_mmsSessionHistory.size() > 500) m_mmsSessionHistory.removeFirst();
        break;
    }
}
QVariantList NetworkPageState::mmsTriageScenes() const
{
    QVariantList result{{QVariantMap{{"key", "auto"}, {"title", QStringLiteral("自动判定")}}}};
    for (const auto &key : Iec61850Triage::sceneKeys()) result.append(QVariantMap{{"key", key}, {"title", Iec61850Triage::sceneTitle(key)}});
    return result;
}
QVariantMap NetworkPageState::mmsTriage(const QString &ied, const QString &leg, const QString &logSession, const QString &sceneKey) const
{
    Iec61850Triage::Input input;
    input.serviceState = accessServiceState();
    input.serviceError = serverMessage();
    QDateTime updatedAt;
    for (const auto &entry : accessIeds()) {
        const auto row = entry.toMap();
        if (row.value("name").toString() != ied) continue;
        for (const auto &item : row.value("legs").toList()) {
            const auto network = item.toMap();
            if (network.value("leg").toString() != leg) continue;
            input.targetSelected = true;
            input.legConfigured = network.value("configured").toBool();
            input.legHasServiceIp = !network.value("ip").toString().trimmed().isEmpty();
            input.activeSessions = network.value("sessions").toList().size();
        }
    }
    for (const auto &entry : mmsDiagnosticSessions()) {
        const auto session = entry.toMap();
        if (logSession.isEmpty() || session.value("logSession").toString() != logSession
            || session.value("ied").toString() != ied || session.value("leg").toString() != leg) continue;
        input.sessionSelected = true;
        input.sessionActive = session.value("active").toBool();
        input.sessionDisconnectObserved = session.value("disconnectObserved").toBool();
        input.observedRcbCount = session.value("rcbs").toList().size();
        input.enabledRcbCount = session.value("enabledRcbCount").toInt();
        input.submittedCount = session.value("submitted").toULongLong();
        input.lastSubmittedAt = session.value("lastAt").toString();
        updatedAt = session.value("updatedAt").toDateTime();
        break;
    }
    const auto verdict = sceneKey.isEmpty() || sceneKey == QLatin1String("auto")
        ? Iec61850Triage::evaluate(input) : Iec61850Triage::evaluateScene(sceneKey, input);
    if (verdict.sceneKey == QLatin1String("service")) updatedAt = m_mmsObservedAt;
    QVariantList steps;
    for (const auto &step : verdict.steps) steps.append(QVariantMap{{"state", step.state}, {"text", step.text}});
    // Read the retained and pending value snapshot, independently of display filters.
    // Only explicit identities may associate diagnostic events with the selected target.
    if (verdict.sceneKey == QLatin1String("access") || verdict.sceneKey == QLatin1String("disconnect")) {
        const auto snapshot = m_mmsLogs.diagnosticSnapshot();
        QSet<QString> includedKinds;
        for (auto it = snapshot.events.crbegin(); it != snapshot.events.crend(); ++it) {
            const auto kind = it->metadata.value(QStringLiteral("eventKind")).toString();
            if (verdict.sceneKey == QLatin1String("access")) {
                if (ied.isEmpty() || leg.isEmpty() || kind != QLatin1String("associationRejected")
                    || it->metadata.value(QStringLiteral("ied")).toString() != ied
                    || it->metadata.value(QStringLiteral("networkLeg")).toString() != leg) continue;
            } else {
                if (logSession.isEmpty() || it->sessionId != logSession
                    || (kind != QLatin1String("localAbortRequested") && kind != QLatin1String("disconnectIndication"))) continue;
            }
            const auto reason = it->metadata.value(QStringLiteral("reason")).toString();
            const auto eventKey = kind + QLatin1Char(':') + reason;
            if (includedKinds.contains(eventKey)) continue;
            includedKinds.insert(eventKey);
            QString fact;
            if (kind == QLatin1String("associationRejected")) {
                fact = reason == QLatin1String("localAddressMismatch") ? QStringLiteral("本端拒绝接入：本地目标地址未匹配可用 IED")
                    : reason == QLatin1String("networkDisabled") ? QStringLiteral("本端拒绝接入：该 IED 网络腿被禁用")
                    : QStringLiteral("本端拒绝接入，未提供更多原因");
            } else if (kind == QLatin1String("localAbortRequested")) {
                fact = QStringLiteral("本端请求中止连接；请求不代表已断开");
            } else {
                fact = reason == QLatin1String("acseReleaseIndication") ? QStringLiteral("协议栈报告 Release 指示")
                    : reason == QLatin1String("acseAbortIndication") ? QStringLiteral("协议栈报告 Abort 指示")
                    : QStringLiteral("协议栈报告断开指示，未提供更多原因");
            }
            const auto time = it->observedAtUtc.isValid() ? it->observedAtUtc.toLocalTime().toString(Qt::ISODate) : QStringLiteral("时间未知");
            steps.append(QVariantMap{{"state", QStringLiteral("observed")},
                {"text", QStringLiteral("通信事件历史观察（%1）：%2。不能据此判定当前故障原因或主动方。").arg(time, fact)}});
        }
    }
    const auto applicability = verdict.applicability == Iec61850Triage::Applicability::Holds ? QStringLiteral("holds")
        : verdict.applicability == Iec61850Triage::Applicability::DoesNotHold ? QStringLiteral("doesNotHold") : QStringLiteral("insufficient");
    const auto severity = verdict.severity == Iec61850Triage::Severity::Critical ? QStringLiteral("critical")
        : verdict.severity == Iec61850Triage::Severity::Warning ? QStringLiteral("warning") : QStringLiteral("info");
    return {{"sceneKey", verdict.sceneKey}, {"sceneTitle", Iec61850Triage::sceneTitle(verdict.sceneKey)},
            {"applicability", applicability}, {"severity", severity}, {"headline", verdict.headline},
            {"reason", verdict.reason}, {"actions", verdict.actions}, {"steps", steps}, {"boundary", verdict.boundary},
            {"updatedAt", updatedAt.isValid() ? updatedAt.toString(Qt::ISODate) : QString()}};
}
bool NetworkPageState::copyMmsConclusion(const QString &ied, const QString &leg, const QString &logSession, const QString &sceneKey) const
{
    auto *clipboard = QGuiApplication::clipboard();
    if (!clipboard) return false;
    const auto result = mmsTriage(ied, leg, logSession, sceneKey);
    const auto applicability = result.value("applicability").toString();
    QStringList lines{QStringLiteral("IEC 61850 通信诊断"), QStringLiteral("对象：%1 / %2 / %3").arg(ied.isEmpty() ? QStringLiteral("服务总览") : ied, leg, logSession),
        QStringLiteral("证据更新时间：%1").arg(result.value("updatedAt").toString().isEmpty() ? QStringLiteral("未知") : result.value("updatedAt").toString()),
        QStringLiteral("%1：%2").arg(result.value("sceneTitle").toString(), applicability == QLatin1String("holds") ? QStringLiteral("成立") : applicability == QLatin1String("doesNotHold") ? QStringLiteral("不成立") : QStringLiteral("证据不足")),
        result.value("headline").toString(), result.value("reason").toString()};
    for (const auto &entry : mmsDiagnosticSessions()) {
        const auto session = entry.toMap();
        if (logSession.isEmpty() || session.value("logSession").toString() != logSession
            || session.value("ied").toString() != ied || session.value("leg").toString() != leg) continue;
        lines.append(QStringLiteral("会话 %1 · 对端 %2 · 接入 %3%4")
            .arg(session.value("id").toString(), session.value("remoteIp").toString(), session.value("connectedAt").toString(),
                 session.value("active").toBool() ? QString() : QStringLiteral(" · 结束 %1").arg(session.value("disconnectedAt").toString())));
        break;
    }
    for (const auto &step : result.value("steps").toList()) lines.append(step.toMap().value("text").toString());
    lines += result.value("actions").toStringList();
    lines.append(result.value("boundary").toString());
    clipboard->setText(lines.join(QLatin1Char('\n')));
    return true;
}
bool NetworkPageState::navigateMmsEvidence(const QString &logSession, const QString &sceneKey)
{
    QString category;
    if (sceneKey == QLatin1String("service")) category = QStringLiteral("service");
    else if (sceneKey == QLatin1String("rcb")) category = QStringLiteral("rcb");
    else if (sceneKey == QLatin1String("report")) category = QStringLiteral("report");
    else category = QStringLiteral("association");
    if (category != QLatin1String("service") && logSession.isEmpty()) return false;
    QString statisticsSegment;
    if (category == QLatin1String("report")) {
        for (const auto &entry : mmsDiagnosticSessions()) {
            const auto session = entry.toMap();
            if (session.value("logSession").toString() == logSession) {
                statisticsSegment = session.value("statisticsSegment").toString();
                break;
            }
        }
    }
    return m_mmsLogs.navigateToSessionEvent(category == QLatin1String("service") ? QString() : logSession, category, statisticsSegment);
}
bool NetworkPageState::navigateMmsRejection(const QString &ied, const QString &leg)
{
    return m_mmsLogs.navigateToMmsRejection(ied, leg);
}
QString NetworkPageState::accessServiceState() const
{
    if (m_network.busy() && !m_restore) return QStringLiteral("starting");
    if (m_server) {
        switch (m_server->state()) {
        case Server61850::Starting: return QStringLiteral("starting");
        case Server61850::Stopping: return QStringLiteral("stopping");
        case Server61850::Running: return QStringLiteral("running");
        case Server61850::Stopped: break;
        }
    }
    if (m_serverStarting) return QStringLiteral("starting");
    return m_serverStartupFailed ? QStringLiteral("failed") : QStringLiteral("stopped");
}
QVariantList NetworkPageState::accessIeds() const
{
    QHash<QString, QVariantList> sessionsByIed;
    QHash<QString, QHash<QString, QVariantList>> sessionsByLeg;
    for (const auto &item : sessions()) {
        const auto session = item.toMap();
        const auto name = session.value("ied").toString();
        sessionsByIed[name].append(session);
        sessionsByLeg[name][session.value("leg").toString()].append(session);
    }
    const QSet<QString> selected(m_selectedIeds.cbegin(), m_selectedIeds.cend());
    const auto &server = m_config.server;
    QVariantList result;
    for (const auto &item : m_config.ieds) {
        const auto name = item.value("name").toString();
        if (!selected.contains(name)) continue;
        QVariantList legs;
        for (const auto &leg : {QStringLiteral("A"), QStringLiteral("B")}) {
            const auto ip = item.value(leg == QLatin1String("A") ? "ip" : "ip_b").toString();
            const bool configured = server.dualNetworkEnabled
                || (leg == QLatin1String("A") ? server.netType != QLatin1String("B")
                                               : server.netType == QLatin1String("B"));
            legs.append(QVariantMap{{"leg", leg}, {"ip", ip}, {"configured", configured},
                                    {"enabled", configured && !ip.isEmpty()},
                                    {"sessions", sessionsByLeg.value(name).value(leg)}});
        }
        const auto iedSessions = sessionsByIed.value(name);
        result.append(QVariantMap{{"name", name}, {"accessPoint", item.value("access_point")},
                                  {"connected", !iedSessions.isEmpty()}, {"sessions", iedSessions},
                                  {"legs", legs}});
    }
    return result;
}
QString NetworkPageState::projectMode() const { return m_imports->projectModeId(); }
bool NetworkPageState::canOperate() const { return m_imports->accounts()->canOperate() && !m_imports->accounts()->locked(); }
bool NetworkPageState::canStopServices() const
{
    const auto mode = projectMode();
    const auto *simulation = mode == QLatin1String(ProjectMode::kStationRemoteCheck)
        ? qobject_cast<SimulationPageState *>(m_imports->simulation()) : nullptr;
    const bool taskManagedStop = mode == QLatin1String(ProjectMode::kMasterStationPointMatch)
        || (mode == QLatin1String(ProjectMode::kStationRemoteCheck) && simulation && simulation->busy())
        || mode == QLatin1String(ProjectMode::kMasterStationSimulation)
        || mode == QLatin1String(ProjectMode::kSequenceForwarding);
    return canOperate() && !m_imports->busy() && !busy() && !startupInProgress() && !m_cancelingStartup && !m_stoppingServices
        && m_preview.isEmpty() && (!parametersFrozen() || taskManagedStop);
}
bool NetworkPageState::channel104Supported() const
{
    return m_imports->hasProject() && ProjectMode::isValid(m_imports->projectModeId())
        && ProjectMode::uiPolicy(m_imports->projectModeId()).channel104;
}
int NetworkPageState::max104Channels() const
{
    return channel104Supported() ? ProjectMode::uiPolicy(m_imports->projectModeId()).max104Channels : 0;
}
bool NetworkPageState::serverSupported() const
{
    return m_imports->hasProject() && ProjectMode::isValid(m_imports->projectModeId())
        && ProjectMode::uiPolicy(m_imports->projectModeId()).channel61850;
}
bool NetworkPageState::editable(bool serverSection) const
{ if (!m_imports->accounts()->canOperate() || m_imports->accounts()->locked()) return false; return (serverSection ? serverSupported() : channel104Supported()) && m_ready && !parametersFrozen() && !busy() && !startupInProgress() && m_preview.isEmpty() && !(serverSection ? activeServer() : active104()); }
void NetworkPageState::setMessage(bool serverSection, const QString &message)
{
    (serverSection ? m_serverMessage : m_clientMessage) = message;
    m_message = message;
}
void NetworkPageState::setLoadMessage(const QString &message)
{
    m_message = message;
    m_clientMessage = channel104Supported() ? message : QString();
    m_serverMessage = serverSupported() ? message : QString();
}
void NetworkPageState::reload()
{
    m_communication.resetProject(m_imports->hasProject() ? m_imports->projectDirectory() : QString(), projectMode());
    const auto directory = m_imports->hasProject() ? m_imports->projectDirectory() : QString();
    if (directory != m_mmsProjectDirectory) {
        m_mmsProjectDirectory = directory;
        m_mmsRunDirectory.clear();
        m_masterReceiverSessions.clear();
        m_mmsLogs.resetProjectHistory();
        m_mmsSessionHistory.clear();
        m_mmsObservedAt = {};
        emit accessDetailsChanged();
    }
    cancelStartup();
    m_failedConfigurationTarget.clear();
    m_invalidConfigurationTarget.clear();
    m_channelErrors.fill({});
    m_lastTx.fill({}); m_lastRx.fill({});
    m_startupFailed = false;
    m_applied104 = {}; m_applied104Batch = {};
    m_startupStatus = QStringLiteral("准备建立通道");
    m_startupDetail = QStringLiteral("配置自动保存，全部就绪后进入数据模拟。");
    emit serviceStartupAborted();
    ++m_generation;
    setLoadMessage({});
    m_serverStartupFailed = false;
    m_serverStartupPending = false;
    m_serverStarting = false;
    if (m_loading) { emit changed(); return; }
    m_ready = false; m_channelCount = 1; m_config = {}; m_selectedIeds.clear(); m_preview.clear();
    m_devices.clear(); m_currentDeviceId.clear(); m_sntpSide = QStringLiteral("other");
    emit devicesChanged();
    m_receivers = Iec61850ReceiverConfigPolicy::defaults(
        !ProjectMode::uiPolicy(projectMode()).masterStationPointMatch);
    refreshIedRows();
    emit receiversChanged();
    if (!m_imports->hasProject()) { emit changed(); return; }
    m_loading = true; m_loadGeneration = m_generation;
    const auto path = m_imports->projectDirectory();
    m_loader.setFuture(QtConcurrent::run([path] { return ChannelConfigRepository::readUnified(path); }));
    emit changed();
}
void NetworkPageState::applySnapshot(const ChannelConfigSnapshot &snapshot)
{
    setLoadMessage(snapshot.error);
    if (!snapshot.error.isEmpty()) return;
    m_config = snapshot;
    // These settings are fixed in the QML workflow, including saved configurations.
    m_config.server.mmsPort = 102;
    m_config.server.netType = QStringLiteral("A");
    auto &client = m_config.client;
    if (client.channels.isEmpty()) client.channels = {{client.remoteIp, true}, {}, {}, {}};
    client.channels.resize(4); client.activeChannel = qBound(0, client.activeChannel, 3);
    if (max104Channels() == 1) {
        // Preserve the chosen endpoint when a saved multi-channel setup becomes single-source.
        const auto current = client.channels.at(client.activeChannel);
        client.channels.fill({});
        client.channels[0] = current;
        client.activeChannel = 0;
        client.remoteIp = current.remoteIp;
    }
    m_channelCount = client.activeChannel + 1;
    for (int i = 0; i < client.channels.size(); ++i)
        if (client.channels[i].enabled || !client.channels[i].remoteIp.isEmpty())
            m_channelCount = qMax(m_channelCount, i + 1);
    QStringList names; for (const auto &ied : snapshot.ieds) names << ied.value("name").toString();
    m_selectedIeds = Iec61850DualNetworkPolicy::resolveSelectedIeds(names, snapshot.server.selectedIeds);
    // Simulation still uses the shared SNTP settings, but never consumes 61850 receiver data.
    if (serverSupported()) {
        auto &receiverJson = m_config.server.receiverNetworkJson;
        if (receiverJson.isEmpty() || !Iec61850ReceiverConfigPolicy::decode(receiverJson, &m_receivers)) {
            // Missing and unreadable receiver settings follow the same legacy defaults.
            // Normalize only the in-memory value; opening the page never saves anything.
            receiverJson.clear();
            const bool includeMonitoringBackend = !ProjectMode::uiPolicy(projectMode()).masterStationPointMatch
                || !snapshot.server.monitoringBackendClientIp.trimmed().isEmpty();
            m_receivers = Iec61850ReceiverConfigPolicy::defaults(includeMonitoringBackend);
            for (auto &receiver : m_receivers.receivers)
                receiver.ip = receiver.role == QLatin1String("remote")
                    ? snapshot.server.remoteDeviceClientIp : snapshot.server.monitoringBackendClientIp;
        }
        if (!directLinkSupported()) m_receivers.directLink = false;
    }
    if (!loadDevices()) return;
    m_ready = true;
    m_timeSyncStatus = Iec61850TimeSyncConfigPolicy::isEnabledMode(m_config.server.timeSync)
        ? QStringLiteral("已启用 · 随服务端启动对时") : QStringLiteral("未启用 · 使用本地时钟");
}
QVariantMap NetworkPageState::fields() const
{
    const auto &c = m_config.client; const auto &s = m_config.server;
    return {{"clientCard", c.netcard}, {"clientIp", c.ip}, {"clientMask", c.mask}, {"clientGateway", c.gateway}, {"port104", c.remotePort}, {"asdu", c.asdu}, {"commonAddressSize", c.commonAddressSize}, {"timeout", c.timeout}, {"format", c.scoFormat}, {"activeChannel", c.activeChannel}, {"receiveIoaOffset", c.receiveIoaOffset},
        {"netcard", s.netcard}, {"netcardB", s.netcardB}, {"dual", s.dualNetworkEnabled}, {"directLink", m_receivers.directLink}, {"directLinkSupported", directLinkSupported()}, {"side", s.netType},
        {"ip", s.localIp}, {"mask", s.localMask}, {"gateway", s.localGateway}, {"ipB", s.localIpB}, {"maskB", s.localMaskB}, {"gatewayB", s.localGatewayB},
        {"routeViaGatewayA", m_receivers.routeViaGatewayA}, {"routeViaGatewayB", m_receivers.routeViaGatewayB},
        {"port", s.mmsPort}, {"sync", Iec61850TimeSyncConfigPolicy::isEnabledMode(s.timeSync)},
        {"sntpIp", s.sntpServer}, {"sntpCard", s.sntpInterface}, {"sntpSide", m_sntpSide}, {"selectedCount", m_selectedIeds.size()}};
}
QVariantList NetworkPageState::channels() const
{
    QVariantList rows;
    for (int i = 0; i < 4; ++i) {
        const auto c = m_config.client.channels.value(i);
        const auto state = m_clients[i] ? m_clients[i]->state() : Client104::Disconnected;
        rows.append(QVariantMap{{"enabled", c.enabled}, {"ip", c.remoteIp}, {"connected", state == Client104::Connected},
            {"error", m_channelErrors[i]},
            {"connectedAt", state == Client104::Connected ? m_connectedAt[i].toString("HH:mm:ss") : QString()},
            {"failed", !m_channelErrors[i].isEmpty() && state == Client104::Disconnected && !(m_clients[i] && m_clients[i]->autoReconnect())},
            {"status", state == Client104::Connected ? "已连接" : m_clients[i] && m_clients[i]->autoReconnect() ? "正在重连" : state == Client104::Connecting ? "连接中" : !m_channelErrors[i].isEmpty() ? "连接失败" : "未连接"}});
    }
    return rows;
}
QVariantList NetworkPageState::channelDiagnostics() const
{
    QVariantList rows;
    const auto states = channels();
    for (int i = 0; i < max104Channels(); ++i) {
        if (!m_config.client.channels.value(i).enabled) continue;
        auto row = states.at(i).toMap();
        const auto *client = m_clients[i];
        row.insert("index", i);
        row.insert("port", m_config.client.remotePort);
        row.insert("asdu", m_config.client.asdu);
        row.insert("current", i == m_config.client.activeChannel);
        row.insert("connectedAt", client && client->isConnected()
            ? m_connectedAt[i].toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")) : QString());
        row.insert("txCount", client ? client->txCount() : quint32(0));
        row.insert("rxCount", client ? client->rxCount() : quint32(0));
        row.insert("lastTx", m_lastTx[i].toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")));
        row.insert("lastRx", m_lastRx[i].toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")));
        row.insert("error", m_channelErrors[i]);
        rows.append(row);
    }
    return rows;
}
void NetworkPageState::scheduleChannelDiagnostics()
{
    if (m_channelDiagnosticsPending) return;
    m_channelDiagnosticsPending = true;
    // Coalesce frame events without refreshing the entire configuration page per APDU.
    QTimer::singleShot(100, this, [this] {
        m_channelDiagnosticsPending = false;
        emit channelDiagnosticsChanged();
    });
}
void NetworkPageState::refreshIedRows()
{
    m_iedModel.replace(m_config.ieds, m_selectedIeds);
    emit iedsChanged();
}
void NetworkPageState::setField(const QString &key, const QVariant &value)
{ updateField(key, value, true); }
void NetworkPageState::projectSwitchInterface()
{
    if (!serverSupported() || m_receivers.directLink) return;
    auto &server = m_config.server;
    // Only the carrier is shared between A and B. Keep the saved B address, mask and gateway.
    server.netcardB = server.netcard;
    m_receivers.switchInterface = server.netcard;
    m_receivers.switchInterfaceB = server.netcard;
    if (channel104Supported()) {
        auto &client = m_config.client;
        client.netcard = server.netcard;
        client.ip = server.localIp;
        client.mask = server.localMask;
        client.gateway = server.localGateway;
    }
}
void NetworkPageState::setFieldDraft(const QString &key, const QString &value)
{
    if (key != QLatin1String("ip") && key != QLatin1String("ipB")
        && key != QLatin1String("mask") && key != QLatin1String("maskB")
        && key != QLatin1String("sntpIp") && key != QLatin1String("receiveIoaOffset")
        && key != QLatin1String("clientIp") && key != QLatin1String("clientMask")
        && key != QLatin1String("clientGateway") && key != QLatin1String("gateway") && key != QLatin1String("gatewayB")) return;
    updateField(key, value, false);
}
void NetworkPageState::updateField(const QString &key, const QVariant &value, bool notify)
{
    const bool clientField = QStringList{"port104", "asdu", "commonAddressSize", "timeout", "format", "activeChannel", "receiveIoaOffset", "clientCard", "clientIp", "clientMask", "clientGateway"}.contains(key);
    const bool syncField = QStringList{"sync", "sntpIp", "sntpCard", "sntpSide"}.contains(key);
    if (!(syncField ? deviceEditable() : editable(!clientField))) return;
    if (!m_receivers.directLink && ((active104() && QStringList{"netcard", "ip", "mask", "gateway"}.contains(key))
        || (activeServer() && QStringList{"clientCard", "clientIp", "clientMask", "clientGateway"}.contains(key)))) return;
    auto &c = m_config.client; auto &s = m_config.server;
    const int number = value.toInt(); const QString text = value.toString().trimmed();
    if (key == "port104") {
        if (c.remotePort != number) {
            m_channelErrors.fill({}); m_lastTx.fill({}); m_lastRx.fill({});
        }
        c.remotePort = number;
    }
    else if (key == "asdu") c.asdu = number;
    else if (key == "commonAddressSize") { if (number != 1 && number != 2) return; c.commonAddressSize = number; }
    else if (key == "timeout") c.timeout = number;
    else if (key == "receiveIoaOffset") {
        if (projectMode() != QLatin1String(ProjectMode::kMasterStationPointMatch)) return;
        bool ok = false;
        const auto offset = text.toLongLong(&ok);
        c.receiveIoaOffset = ok && offset >= -0xffffff && offset <= 0xffffff ? int(offset) : 0x1000000;
    }
    else if (key == "format") c.scoFormat = number;
    else if (key == "activeChannel") { if (number < 0 || number >= max104Channels()) return; c.activeChannel = number; m_channelCount = qMax(m_channelCount, number + 1); }
    else if (key == "clientCard") {
        if (serverSupported() && !m_receivers.directLink) {
            updateField(QStringLiteral("netcard"), value, notify);
            return;
        }
        c.netcard = text;
        for (const auto &entry : m_interfaces) {
            const auto row = entry.toMap();
            if (row.value("name").toString() != text) continue;
            c.ip = row.value("ip").toString();
            c.mask = row.value("mask").toString().isEmpty() ? QStringLiteral("255.255.255.0") : row.value("mask").toString();
            c.gateway = row.value("gateway").toString();
            break;
        }
    }
    else if (key == "clientIp") { c.ip = text; if (serverSupported() && !m_receivers.directLink) s.localIp = text; }
    else if (key == "clientMask") { c.mask = text; if (serverSupported() && !m_receivers.directLink) s.localMask = text; }
    else if (key == "clientGateway") { c.gateway = text; if (serverSupported() && !m_receivers.directLink) s.localGateway = text; }
    else if (key == "dual") {
        if (value.toBool() && m_receivers.directLink) return;
        s.dualNetworkEnabled = value.toBool();
        m_sntpSide = availableTimeSyncSide(m_sntpSide);
    }
    else if (key == "routeViaGatewayA") m_receivers.routeViaGatewayA = value.toBool();
    else if (key == "routeViaGatewayB") m_receivers.routeViaGatewayB = value.toBool();
    else if (key == "directLink") {
        if (value.toBool() && (s.dualNetworkEnabled || !directLinkSupported())) return;
        if (m_receivers.directLink == value.toBool()) {
            // A click on the selected checkable button still toggles its visual state.
            if (notify) emit fieldsChanged();
            return;
        }
        m_receivers.directLink = value.toBool();
        m_receivers.directLinkVisited = true;
        projectDevices();
        if (notify) emit fieldsChanged();
        return;
    }
    else if (key == "netcard") {
        s.netcard = text;
        for (const auto &entry : m_interfaces) {
            const auto row = entry.toMap();
            if (row.value("name").toString() != text) continue;
            s.localIp = row.value("ip").toString();
            s.localMask = row.value("mask").toString();
            if (s.localMask.isEmpty()) s.localMask = QStringLiteral("255.255.255.0");
            if (channel104Supported() && !m_receivers.directLink)
                s.localGateway = row.value("gateway").toString();
            break;
        }
        projectSwitchInterface();
    } else if (key == "ip") { s.localIp = text; if (channel104Supported() && !m_receivers.directLink) c.ip = text; }
    else if (key == "ipB") s.localIpB = text;
    else if (key == "mask") { s.localMask = text; if (channel104Supported() && !m_receivers.directLink) c.mask = text; }
    else if (key == "maskB") s.localMaskB = text;
    else if (key == "gateway") { s.localGateway = text; if (channel104Supported() && !m_receivers.directLink) c.gateway = text; }
    else if (key == "gatewayB") s.localGatewayB = text;
    else if (key == "sync") {
        s.timeSync = Iec61850TimeSyncConfigPolicy::modeName(value.toBool());
        m_timeSyncStatus = value.toBool() ? QStringLiteral("已启用 · 建立通道时开始对时") : QStringLiteral("未启用 · 使用本地时钟");
    }
    else if (key == "sntpIp") s.sntpServer = text;
    else if (key == "sntpCard") s.sntpInterface = text;
    else if (key == "sntpSide") {
        if (!QStringList{"other", "uplink", "downlink", "downlinkB"}.contains(text)) return;
        m_sntpSide = availableTimeSyncSide(text);
    }
    else return;
    if (!notify) return;
    // Local adapter settings describe the next setup, not the live protocol state.
    if (key == "netcard" || key == "clientCard" || key == "clientIp" || key == "clientMask" || key == "clientGateway"
        || key == "ip" || key == "ipB" || key == "mask" || key == "maskB" || key == "gateway" || key == "gatewayB"
        || key == "sntpCard" || key == "sntpIp")
        emit fieldsChanged();
    else emit changed();
}
void NetworkPageState::addChannel()
{
    if (!editable(false) || max104Channels() <= 1) return;
    for (int i = 0; i < max104Channels(); ++i) {
        if (m_config.client.channels[i].enabled) continue;
        m_config.client.channels[i].enabled = true;
        m_channelErrors[i].clear();
        m_lastTx[i] = {}; m_lastRx[i] = {};
        m_channelCount = qMax(m_channelCount, i + 1);
        if (!m_config.client.channels.value(m_config.client.activeChannel).enabled) m_config.client.activeChannel = i;
        emit changed(); return;
    }
}
void NetworkPageState::removeChannel(int index)
{
    if (!editable(false) || activeServer() || max104Channels() <= 1
        || m_channelCount <= 1 || index < 0 || index >= m_channelCount) return;
    auto &client = m_config.client;
    for (int i = index; i + 1 < m_channelCount; ++i) {
        client.channels[i] = client.channels.at(i + 1);
        m_channelErrors[i] = m_channelErrors[i + 1];
    }
    client.channels[--m_channelCount] = {};
    m_channelErrors[m_channelCount].clear();
    m_lastTx.fill({}); m_lastRx.fill({});
    if (client.activeChannel > index) {
        --client.activeChannel;
    } else if (client.activeChannel == index) {
        client.activeChannel = 0;
        for (int i = 0; i < m_channelCount; ++i) {
            if (client.channels.at(i).enabled) {
                client.activeChannel = i;
                break;
            }
        }
    }
    client.remoteIp = client.channels.at(client.activeChannel).remoteIp;
    emit changed();
}
void NetworkPageState::setChannel(int index, bool enabled, const QString &ip)
{ updateChannel(index, enabled, ip, true); }
void NetworkPageState::setChannelDraft(int index, bool enabled, const QString &ip)
{ updateChannel(index, enabled, ip, false); }
void NetworkPageState::updateChannel(int index, bool enabled, const QString &ip, bool notify)
{
    if (!canEditChannel(index)) return;
    if (active104() && m_config.client.channels.value(index).enabled != enabled) return;
    if (m_config.client.channels[index].remoteIp != ip.trimmed() || m_config.client.channels[index].enabled != enabled) {
        m_channelErrors[index].clear();
        m_lastTx[index] = {}; m_lastRx[index] = {};
    }
    m_config.client.channels[index] = {ip.trimmed(), enabled};
    m_channelCount = qMax(m_channelCount, index + 1);
    if (!enabled && m_config.client.activeChannel == index) {
        for (int i = 0; i < max104Channels(); ++i)
            if (m_config.client.channels.value(i).enabled) { m_config.client.activeChannel = i; break; }
    }
    if (notify) emit changed();
}
void NetworkPageState::setReceiver(int index, const QString &key, const QString &value)
{ updateReceiver(index, key, value, true); }
void NetworkPageState::setReceiverDraft(int index, const QString &key, const QString &value)
{
    if (key != QLatin1String("ip") && key != QLatin1String("ipB")
        && key != QLatin1String("localIp") && key != QLatin1String("localMask")) return;
    updateReceiver(index, key, value, false);
}
void NetworkPageState::updateReceiver(int index, const QString &key, const QString &value, bool notify)
{
    if (!editable(true) || index < 0 || index >= m_receivers.receivers.size()) return;
    auto &row = m_receivers.receivers[index];
    if (key == "role" && (value == "remote" || value == "backend")) row.role = value;
    else if (key == "ip") row.ip = value.trimmed();
    else if (key == "ipB") row.ipB = value.trimmed();
    else if (key == "localIp") row.localIp = value.trimmed();
    else if (key == "localMask") row.localMask = value.trimmed();
    else if (key == "directInterface") {
        const auto selected = value.trimmed();
        if (row.directInterface != selected) {
            row.directInterface = selected;
            row.localIp.clear(); row.localMask = QStringLiteral("255.255.255.0");
            for (const auto &card : NetworkInterfaceQuery::physicalInterfaces(m_interfaceReader())) {
                if (card.name != selected) continue;
                row.localIp = card.ip;
                if (!card.netmask.isEmpty()) row.localMask = card.netmask;
                break;
            }
        }
    }
    else if (key == "enabled") row.enabled = value == "true";
    else return;
    if (notify) { emit receiversChanged(); emit changed(); }
}
void NetworkPageState::addReceiver()
{
    if (!editable(true) || m_receivers.receivers.size() >= 32) return;
    appendReceiver(); emit receiversChanged(); emit changed();
}
void NetworkPageState::appendReceiver()
{
    int id = 1; QString name; QSet<QString> names;
    for (const auto &r : m_receivers.receivers) names.insert(r.name);
    do { name = QStringLiteral("接收方 %1").arg(id++); } while (names.contains(name));
    m_receivers.receivers.append({name, "remote", {}, {}, {}, true});
}
void NetworkPageState::removeReceiver(int index)
{
    if (!editable(true) || index < 0 || index >= m_receivers.receivers.size()) return;
    m_receivers.receivers.removeAt(index); emit receiversChanged(); emit changed();
}
void NetworkPageState::selectIed(const QString &name, bool enabled)
{
    if (!editable(true)) return;
    const int row = m_iedModel.rowForName(name);
    if (row < 0 || m_iedModel.isSelected(row) == enabled) return;
    m_selectedIeds.removeAll(name);
    if (enabled) m_selectedIeds.append(name);
    m_iedModel.setSelected(row, enabled);
    emit iedsChanged();
    emit fieldsChanged();
}
void NetworkPageState::toggleAllIeds()
{
    if (!editable(true) || m_iedModel.rowCount() == 0) return;
    const bool selectAll = m_selectedIeds.size() != m_iedModel.rowCount();
    m_selectedIeds.clear();
    if (selectAll) for (const auto &ied : m_config.ieds) m_selectedIeds << ied.value("name").toString();
    m_iedModel.setAllSelected(selectAll);
    emit iedsChanged();
    emit fieldsChanged();
}
void NetworkPageState::filterIeds(const QString &text, bool dualNetwork)
{
    m_iedFilter.setFilterRole(dualNetwork ? NetworkIedModel::SearchBRole : NetworkIedModel::SearchARole);
    m_iedFilter.setFilterFixedString(text.trimmed());
}
QString NetworkPageState::networkCardConflict() const
{
    if (!channel104Supported() || !serverSupported()) return {};
    if (!m_receivers.directLink) return {};
    auto receivers = m_receivers;
    receivers.switchInterface = m_config.server.netcard;
    receivers.switchInterfaceB = m_config.server.netcardB;
    for (const auto &settings : clientNetworkSettings()) {
        const auto error = Iec61850ReceiverConfigPolicy::validate104InterfaceSeparation(
            settings.netcard, receivers, m_config.server.netType == "B", m_config.server.dualNetworkEnabled);
        if (!error.isEmpty()) return error;
    }
    return {};
}
QString NetworkPageState::validate104()
{
    m_invalidConfigurationTarget = QStringLiteral("settings:0");
    const auto invalid = [this](const QString &target, const QString &message) {
        m_invalidConfigurationTarget = target;
        return message;
    };
    const auto &c = m_config.client;
    const auto settings = clientNetworkSettings();
    if (settings.isEmpty()) return QStringLiteral("请启用至少一个 104 通道。");
    QStringList deviceSuffixes;
    if (m_receivers.directLink) {
        const auto rows = devices();
        for (int i = 0; i < rows.size(); ++i) {
            const auto row = rows.at(i).toMap();
            if (row.value(QStringLiteral("channelIndex")).toInt() >= 0 && row.value(QStringLiteral("enabled")).toBool())
                deviceSuffixes.append(QStringLiteral("_%1").arg(i));
        }
    }
    QSet<QString> cards, localAddresses;
    for (int i = 0; i < settings.size(); ++i) {
        const auto &network = settings.at(i);
        const auto target = [&](const QString &field) {
            return m_receivers.directLink ? staticNetworkControl(QStringLiteral("device_uplink"), field, deviceSuffixes.value(i))
                : staticNetworkControl(serverSupported() ? QStringLiteral("shared") : QStringLiteral("uplink"), field);
        };
        const auto networkError = NetworkStaticConfiguration::validate(network);
        if (!networkError.isEmpty()) return invalid(target(
            NetworkDhcpConfiguration::validateInterface(network.netcard).isEmpty() ? staticNetworkField(network) : QStringLiteral("card")),
            QStringLiteral("104 网络设置：") + networkError);
        if (cards.contains(network.netcard) || localAddresses.contains(network.ip))
            return invalid(target(cards.contains(network.netcard) ? QStringLiteral("card") : QStringLiteral("ip")),
                QStringLiteral("各 104 上行的网卡和本机 IP 不能重复。"));
        cards.insert(network.netcard); localAddresses.insert(network.ip);
        bool found = false;
        for (const auto &row : m_interfaces)
            if (row.toMap().value("name").toString() == network.netcard) { found = true; break; }
        if (!found) return invalid(target(QStringLiteral("card")), QStringLiteral("104 所选网卡不可用，请重新选择。"));
    }
    const auto conflict = networkCardConflict();
    if (!conflict.isEmpty()) return conflict;
    if ((c.commonAddressSize != 1 && c.commonAddressSize != 2)
        || (c.commonAddressSize == 1 && (c.asdu < 1 || c.asdu > 254)))
        return invalid(c.commonAddressSize != 1 && c.commonAddressSize != 2 ? QStringLiteral("settings:0:cmb_network_settings_ca_length") : QStringLiteral("settings:0:le_network_settings_asdu"),
                       QStringLiteral("1 字节公共地址（CA）须为 1–254；公共地址长度须为 1 或 2 字节。"));
    if (projectMode() == QLatin1String(ProjectMode::kMasterStationPointMatch)
        && (c.receiveIoaOffset < -0xffffff || c.receiveIoaOffset > 0xffffff))
        return invalid(QStringLiteral("settings:0:le_network_settings_receiveIoaOffset"), QStringLiteral("接收 IOA 偏移须为 -16777215 至 16777215 的整数。"));
    if (c.remotePort < 1 || c.remotePort > 65535 || c.asdu < 1 || c.asdu > 65535
        || c.timeout < 100 || c.timeout > 60000 || c.scoFormat < 0 || c.scoFormat > 2)
        return invalid(c.remotePort < 1 || c.remotePort > 65535 ? QStringLiteral("settings:0:le_network_settings_port104")
            : c.asdu < 1 || c.asdu > 65535 ? QStringLiteral("settings:0:le_network_settings_asdu")
            : c.timeout < 100 || c.timeout > 60000 ? QStringLiteral("settings:0:le_network_settings_timeout")
            : QStringLiteral("settings:0:cmb_network_settings_command_format"),
            QStringLiteral("请检查端口、公共地址（CA）、命令确认超时（100–60000 ms）及命令格式。"));
    QSet<QString> used;
    for (int i = 0; i < c.channels.size(); ++i) {
        const auto &channel = c.channels.at(i);
        if (!channel.enabled) continue;
        m_invalidConfigurationTarget = channelConfigurationTarget(i);
        const auto error = addressInputError(QStringLiteral("104"), channel.remoteIp);
        if (!error.isEmpty())
            return QStringLiteral("请填写完整且有效的 %1 IPv4 地址。").arg(
                projectMode() == QLatin1String(ProjectMode::kMasterStationPointMatch)
                    ? QStringLiteral("主站对点模块") : QStringLiteral("通信网关机 / 远动机"));
        if (!m_receivers.directLink && channel.remoteIp.trimmed() == c.ip.trimmed())
            return QStringLiteral("104 通道 %1：对端 IP %2 与本机 IP 相同。请填写对端设备的 IP；本机联调请使用回环地址（如 127.0.0.1）。")
                .arg(i + 1).arg(channel.remoteIp.trimmed());
        if (!m_receivers.directLink && Iec61850NetworkValidation::isSubnetBroadcast(channel.remoteIp, c.ip, c.mask))
            return QStringLiteral("104 对端 IP 不能使用本机网段的广播地址。");
        if (used.contains(channel.remoteIp)) return QStringLiteral("启用通道的目标 IP 不能重复。");
        used.insert(channel.remoteIp);
    }
    if (m_receivers.directLink) {
        for (const auto &entry : devices()) {
            const auto row = entry.toMap();
            if (row.value("channelIndex").toInt() < 0 || !row.value("enabled").toBool()) continue;
            m_invalidConfigurationTarget = channelConfigurationTarget(row.value("channelIndex").toInt());
            const auto remote = row.value("ip104").toString();
            const auto local = row.value("clientIp").toString();
            const auto mask = row.value("clientMask").toString();
            if (Iec61850NetworkValidation::isSubnetBroadcast(remote, local, mask))
                return QStringLiteral("104 对端 IP 不能使用本机网段的广播地址。");
            if (remote == local || !Iec61850NetworkValidation::isSameSubnet(remote, local, mask))
                return QStringLiteral("104 远端 IP 与本机 IP 必须不同且属于同一网段。");
        }
    }
    if (used.isEmpty() || !c.channels.value(c.activeChannel).enabled) return QStringLiteral("请启用至少一个通道，并选择一个已启用的当前通道。");
    if (!serverSupported()) {
        Iec61850TimeSyncConfig sync;
        const auto error = resolveTimeSync(&sync);
        if (!error.isEmpty()) return error;
    }
    return {};
}
QString NetworkPageState::prepareServer()
{
    m_invalidConfigurationTarget = QStringLiteral("settings:1");
    const auto conflict = networkCardConflict();
    if (!conflict.isEmpty()) return conflict;
    auto &s = m_config.server;
    if (projectMode() == QLatin1String(ProjectMode::kStationRemoteCheck)) {
        bool remote = false, backend = false;
        for (const auto &entry : m_devices) {
            const auto row = entry.toMap();
            if (!row.value("enabled").toBool()) continue;
            remote |= row.value("role") == "remote";
            backend |= row.value("role") == "backend";
        }
        if (!remote || !backend) return QStringLiteral("站内远动校核需要启用远动机和监控后台。");
    }
    if (m_receivers.directLink && !directLinkSupported())
        return QStringLiteral("当前系统不支持多网卡直连。");
    if (m_receivers.directLink) {
        bool carrierSelected = false;
        for (const auto &entry : m_devices) {
            const auto row = entry.toMap();
            if (!row.value("enabled").toBool() || row.value("role") == "master") continue;
            carrierSelected |= row.value("iedCarrier").toBool();
        }
        if (ProjectMode::uiPolicy(projectMode()).sequenceForwarding && !carrierSelected)
            return QStringLiteral("请选择承载模拟 IED 的网卡。");
    }
    if (m_selectedIeds.isEmpty()) return m_config.ieds.isEmpty()
        ? QStringLiteral("当前工程没有可模拟的 IED，请先导入 SCD 文件。")
        : QStringLiteral("当前 IED 模拟范围为空，请恢复工程范围。");
    if (!QFileInfo(s.scdFile).isFile()) return QStringLiteral("请先导入有效的 SCD 文件。");
    m_receivers.switchInterface = s.netcard; m_receivers.switchInterfaceB = s.netcardB;
    const bool useB = s.netType == "B";
    const Iec61850NetworkSettings networkA{s.netcard, s.localIp, s.localMask, s.localGateway};
    const Iec61850NetworkSettings networkB{s.netcardB, s.localIpB, s.localMaskB, s.localGatewayB};
    const auto configError = Iec61850DualNetworkPolicy::validateConfig(s);
    if (!configError.isEmpty()) {
        const bool errorA = !Iec61850NetworkValidation::validate(networkA).isEmpty();
        const bool errorB = !errorA && !Iec61850NetworkValidation::validate(networkB).isEmpty();
        auto field = errorA ? staticNetworkField(networkA) : errorB ? staticNetworkField(networkB) : QStringLiteral("ip");
        m_invalidConfigurationTarget = staticNetworkControl(QStringLiteral("shared"), field,
            !errorA && field != QLatin1String("card") ? QStringLiteral("_b") : QString());
        return configError;
    }
    if (m_receivers.directLink) {
        const auto cards = NetworkInterfaceQuery::physicalInterfaces(m_interfaceReader());
        for (const auto &receiver : m_receivers.receivers) {
            if (!receiver.enabled) continue;
            const auto name = receiver.directInterface.trimmed();
            const auto found = std::find_if(cards.cbegin(), cards.cend(), [&](const auto &card) { return card.name == name; });
            if (found == cards.cend()) {
                const int receiverIndex = int(&receiver - m_receivers.receivers.constData());
                const auto rows = devices();
                for (int i = 0; i < rows.size(); ++i)
                    if (rows.at(i).toMap().value(QStringLiteral("receiverIndex")).toInt() == receiverIndex)
                        m_invalidConfigurationTarget = QStringLiteral("cmb_network_device_card_%1").arg(i);
                return receiver.name + QStringLiteral("：请选择存在的直连网卡。");
            }
        }
    }
    QVector<Iec61850IedAddressRow> rows;
    QVector<Iec61850ServiceEndpoint> endpoints;
    const QSet<QString> selectedIeds(m_selectedIeds.cbegin(), m_selectedIeds.cend());
    for (const auto &ied : m_config.ieds) {
        const QString name = ied.value("name").toString(); const bool selected = selectedIeds.contains(name);
        const QString a = ied.value("ip").toString(), b = ied.value("ip_b").toString();
        rows.append({name, a, b, selected});
        if (selected) {
            if ((s.dualNetworkEnabled || !useB) && !a.isEmpty()) endpoints.append({name, a, "A"});
            if ((s.dualNetworkEnabled || useB) && !b.isEmpty()) endpoints.append({name, b, "B"});
        }
    }
    if (endpoints.isEmpty()) return QStringLiteral("所选 IED 没有服务 IP，请核对 SCD 中的地址。");
    auto error = Iec61850DualNetworkPolicy::validateBindings(endpoints, s.dualNetworkEnabled);
    if (!error.isEmpty()) return error;
    if (m_receivers.directLink && s.dualNetworkEnabled)
        return QStringLiteral("IEC 61850 A/B 双网仅支持交换机接入。");
    Iec61850ReceiverConfigPolicy::InvalidField receiverFailure;
    error = Iec61850ReceiverConfigPolicy::validate(m_receivers, useB, s.dualNetworkEnabled, &receiverFailure);
    if (!error.isEmpty()) {
        const auto rows = devices();
        if (receiverFailure.receiver >= 0 && !receiverFailure.field.isEmpty())
            for (int i = 0; i < rows.size(); ++i)
                if (rows.at(i).toMap().value(QStringLiteral("receiverIndex")).toInt() == receiverFailure.receiver)
                    m_invalidConfigurationTarget = QStringLiteral("%1_network_device_%2_%3")
                        .arg(receiverFailure.field == QLatin1String("card") ? QStringLiteral("cmb") : QStringLiteral("le"),
                             receiverFailure.field).arg(i);
        if (!m_receivers.directLink && m_invalidConfigurationTarget == QLatin1String("settings:1")
            && ((useB ? networkB : networkA).netcard.trimmed().isEmpty()))
            m_invalidConfigurationTarget = QStringLiteral("cmb_network_shared_card");
        return error;
    }
    error = m_receivers.directLink
        ? ReceiverNetworkPlanPolicy::buildDirectIedOnly(m_receivers, useB, rows, &m_plan)
        : ReceiverNetworkPlanPolicy::build(m_receivers, networkA, networkB, useB, s.dualNetworkEnabled, rows, &m_plan, true);
    if (!error.isEmpty()) {
        // appendLeg validates the selected local address without the route gateway.
        auto network = useB ? networkB : networkA;
        network.gateway.clear();
        if (!m_receivers.directLink && !s.dualNetworkEnabled
            && !Iec61850NetworkValidation::validate(network).isEmpty())
            m_invalidConfigurationTarget = staticNetworkControl(QStringLiteral("shared"), staticNetworkField(network));
        return error;
    }
    if (channel104Supported() && m_receivers.directLink)
        for (const auto &network : clientNetworkSettings()) m_plan.reserved104Interfaces.append(network.netcard.trimmed());
    error = ReceiverNetworkPlanPolicy::validate(m_plan);
    if (!error.isEmpty()) return error;
    error = resolveTimeSync(&m_sync);
    const bool independentSync = requiresIndependentTimeSync();
    if (error.isEmpty() && independentSync) m_sync.enabled = false;
    else if (error.isEmpty()) error = Iec61850TimeSyncConfigPolicy::appendToPlan(m_sync, &m_plan);
    if (!error.isEmpty()) return error;
    s.selectedIeds = m_selectedIeds; s.receiverNetworkJson = Iec61850ReceiverConfigPolicy::encode(m_receivers);
    if (m_receivers.directLink) {
        const auto &leg = m_plan.legs.first();
        auto config = QJsonDocument::fromJson(s.receiverNetworkJson.toUtf8()).object();
        config.insert(QStringLiteral("directCarrier"), QJsonObject{
            {"leg", leg.name}, {"interface", leg.carrier}, {"ip", leg.addresses.first()}, {"mask", leg.mask}});
        s.receiverNetworkJson = QString::fromUtf8(QJsonDocument(config).toJson(QJsonDocument::Compact));
    }
    m_config.scdChanged = false;
    s.remoteDeviceClientIp.clear(); s.monitoringBackendClientIp.clear();
    for (const auto &r : m_receivers.receivers) if (r.enabled) {
        auto &ip = r.role == "remote" ? s.remoteDeviceClientIp : s.monitoringBackendClientIp;
        if (ip.isEmpty()) ip = useB ? r.ipB : r.ip;
    }
    return {};
}
void NetworkPageState::save(bool serverSection, bool startupAuthorized, bool serverPlanPrepared)
{
    if (!(serverSection ? serverSupported() : channel104Supported())) {
        setMessage(serverSection, QStringLiteral("当前工程模式不使用此通道。")); emit serviceStartupAborted(); emit changed(); return;
    }
    if (serverSection && !startupAuthorized && requiresIndependentTimeSync() && !m_timeSyncActive) {
        setMessage(true, QStringLiteral("请使用建立通道，先配置 104 网络并启动上行对时。"));
        emit serviceStartupAborted(); emit changed(); return;
    }
    const bool startupEditable = startupAuthorized && startupInProgress() && canOperate() && m_ready
        && !parametersFrozen() && !busy() && m_preview.isEmpty()
        && (serverSection ? !activeServer() : !clientsConnecting());
    if ((!editable(serverSection) && !startupEditable) || m_imports->busy()) {
        QString reason;
        if (!canOperate())
            reason = m_imports->accounts()->locked()
                ? QStringLiteral("当前会话已锁定，解锁后才能保存或启动通道。")
                : QStringLiteral("当前账号没有保存或启动通道的权限。");
        else if (!m_ready)
            reason = QStringLiteral("通道配置仍在加载，请稍后重试。");
        else if (parametersFrozen())
            reason = QStringLiteral("当前工程有导入或对点任务正在进行，暂不能保存或启动通道。");
        else if (busy())
            reason = QStringLiteral("正在处理通道操作，请等待当前操作完成后重试。");
        else if (!m_preview.isEmpty())
            reason = QStringLiteral("请先确认或取消当前网络方案，再保存或启动通道。");
        else
            reason = serverSection ? QStringLiteral("61850 服务已启动，请先停止服务后再修改配置。")
                                      : QStringLiteral("104 通道正在使用，请先断开后再修改配置。");
        setMessage(serverSection, reason);
        emit serviceStartupAborted();
        emit changed();
        return;
    }
    m_restore = false;
    // The unified startup has just validated this plan before authorization and
    // freezes configuration before the synchronous call to save().
    const auto error = serverSection ? (serverPlanPrepared && startupInProgress() ? QString() : prepareServer()) : validate104();
    setMessage(serverSection, error);
    if (!error.isEmpty()) { emit configurationInvalid(serverSection); emit serviceStartupAborted(); emit changed(); return; }
    m_config.client.remoteIp = m_config.client.channels.value(m_config.client.activeChannel).remoteIp;
    QStringList endpoints;
    for (const auto &channel : m_config.client.channels) if (channel.enabled) endpoints.append(channel.remoteIp);
    const auto authorizationTarget = serverSection ? QStringLiteral("启动 61850：网卡 %1，%2 台 IED，%3 个接收方").arg(m_plan.legs.first().carrier).arg(m_selectedIeds.size()).arg(receivers().size()) : QStringLiteral("连接 104：%1，端口 %2").arg(endpoints.join(QStringLiteral("、"))).arg(m_config.client.remotePort);
    if (!startupAuthorized && !m_imports->accounts()->authorize(this, serverSection ? "START_61850_SERVICE" : "APPLY_NETWORK_104", authorizationTarget, [this,serverSection]{save(serverSection);})) return;
    const bool includeServer = serverSupported();
    m_config.server.selectedIeds = m_selectedIeds.isEmpty()
        ? QStringList{Iec61850DualNetworkPolicy::noIedSelectedSentinel()} : m_selectedIeds;
    if (includeServer && !serverSection && !serverPlanPrepared)
        m_config.server.receiverNetworkJson = receiverNetworkForSave();
    serializeDevices();
    const auto copy = m_config;
    if (serverSection) { m_serverStartupFailed = false; m_serverStartupPending = false; }
    m_busy = true; m_saveServer = serverSection; m_saveStartup = startupAuthorized;
    setMessage(serverSection, serverSection ? QStringLiteral("正在保存 61850 配置…") : QStringLiteral("正在保存 104 配置…"));
    if (!startupAuthorized) emit serviceStartupStarted();
    m_saver.setFuture(QtConcurrent::run([copy, includeServer] { return ChannelConfigRepository::saveUnified(copy.directory, copy.client, copy.server, includeServer); }));
    emit changed();
}
void NetworkPageState::connect104() {
#ifdef PMG_WINDOWS_DEMO
    setMessage(false, QStringLiteral("Windows 演示版不支持网络配置和真实通信。")); emit changed();
#else
    save(false);
#endif
}
void NetworkPageState::disconnect104()
{
    if (projectMode() == QLatin1String(ProjectMode::kStationRemoteCheck)) { stopAllServices(); return; }
    cancelStartup();
    emit serviceStartupAborted();
    if (projectMode()==QLatin1String(ProjectMode::kMasterStationPointMatch) || projectMode()==QLatin1String(ProjectMode::kMasterStationSimulation)) { emit servicesStopRequested(); return; }
    m_imports->accounts()->invalidate(this); m_communication.manualDisconnect();
    for (auto *client : m_clients) if (client) client->disconnect();
    m_timeSync.stopTimeSync(); m_clientNetwork.stopTimeSync(); m_timeSyncActive = false; emit changed(); }
void NetworkPageState::startServer() {
#ifdef PMG_WINDOWS_DEMO
    setMessage(true, QStringLiteral("Windows 演示版不支持网络配置和真实通信。")); emit changed();
#else
    save(true);
#endif
}
void NetworkPageState::confirmNetwork(bool accepted)
{
    if (accepted && !m_imports->accounts()->check()) return;
    if (m_preview.isEmpty() || busy()) return;
    if (!accepted) {
        cancelStartup();
        m_startupStatus = QStringLiteral("本次建立已取消");
        m_startupDetail = QStringLiteral("配置已保存，本次未应用网络或启动新的服务。");
        emit serviceStartupAborted();
        m_preview.clear();
        setMessage(true, m_restore ? QStringLiteral("已取消清理，网络配置保持不变。") : QStringLiteral("已取消网络应用，服务未启动。"));
        emit changed(); return;
    }
    if (parametersFrozen()) return;
    if (m_restore) {
        const auto current = m_recoveryReader();
        const QString updated = current.preview();
        m_recovery = current;
        if (!current.needsRecovery()) { m_preview.clear(); setMessage(true, QStringLiteral("没有待清理的临时网络配置。")); emit changed(); return; }
        if (updated != m_preview) { m_preview = updated; setMessage(true, QStringLiteral("清理范围已变化，请核对后重新确认。")); emit changed(); return; }
    }
    m_preview.clear();
    if (!m_restore) m_serverStartupFailed = false;
    m_serverStarting = !m_restore;
    if (!m_restore) {
        m_mmsRunDirectory = m_imports->projectDirectory();
        logMmsEvent({}, QStringLiteral("service"), QStringLiteral("服务"), QStringLiteral("正在准备网络并启动服务"),
                    mmsStartupDetail(m_config.server.mmsPort, mmsBindings(m_config, m_selectedIeds)),
                    QStringLiteral("info"), {}, QStringLiteral("本机网络准备"));
    }
    m_busy = true; m_serverStatus = m_restore ? QStringLiteral("正在清理临时网络配置…") : QStringLiteral("正在应用网络与启动服务…");
    emit changed();
    if (!m_restore && m_saveStartup && startupInProgress() && requiresIndependentTimeSync() && !m_timeSyncActive) {
        Iec61850TimeSyncConfig independentSync;
        const auto error = resolveTimeSync(&independentSync);
        if (!error.isEmpty()) {
            m_busy = false; m_serverStarting = false; cancelStartup(); m_startupFailed = true;
            setMessage(false, error); emit serviceStartupAborted(); emit changed();
            emit networkOperationFailed(QStringLiteral("SNTP 对时失败"), error); return;
        }
        m_combinedStartup = true; m_combined104Applied = true; m_combinedSyncPending = true;
        m_network.startCombined({}, m_plan, m_sync, independentSync, quint16(m_config.server.mmsPort));
    } else {
        m_network.start(m_plan, m_restore ? Iec61850TimeSyncConfig{} : m_sync, quint16(m_config.server.mmsPort), m_restore);
    }
}
void NetworkPageState::restoreNetwork()
{
#ifdef PMG_WINDOWS_DEMO
    setMessage(true, QStringLiteral("Windows 演示版不支持网络清理。")); emit changed();
    return;
#endif
    if ((!serverSupported() && !channel104Supported()) || parametersFrozen() || busy() || activeServer() || active104() || !m_preview.isEmpty()) return;
    refreshRecovery();
    if (!recoveryPending()) { setMessage(true, QStringLiteral("没有待清理的临时网络配置。")); emit changed(); return; }
    if (!m_imports->accounts()->authorize(this,"RESTORE_NETWORK",QStringLiteral("清理本机临时网络配置"),[this]{restoreNetwork();})) return;
    m_restore = true; m_preview = m_recovery.preview(); emit changed();
}
bool NetworkPageState::acceptsMmsEvents() const
{
    return !m_mmsRunDirectory.isEmpty() && m_imports->hasProject()
        && m_mmsRunDirectory == m_imports->projectDirectory();
}

void NetworkPageState::logMmsEvent(const PowerComm::Iec61850::AssociationInfo &association,
                                   const QString &category, const QString &label, const QString &summary,
                                   const QString &detail, const QString &severity, const QDateTime &observedAt,
                                   const QString &source, const QVariantMap &metadata)
{
    if (!acceptsMmsEvents()) return;
    if (category == QLatin1String("service"))
        m_mmsObservedAt = observedAt.isValid() ? observedAt : QDateTime::currentDateTime();
    CommunicationEventRecord record;
    record.protocol = QStringLiteral("IEC 61850");
    record.channelId = association.iedName.isEmpty() ? QStringLiteral("61850 服务")
        : association.iedName + (association.networkLeg.isEmpty() ? QString() : QStringLiteral(" · %1网").arg(association.networkLeg));
    const bool matchesSession = association.associationId && matchesMmsAssociation(m_sessions.value(association.associationId), association);
    if (matchesSession)
        record.sessionId = m_sessions.value(association.associationId).value("logSession").toString();
    record.localEndpoint = association.localIp;
    record.remoteEndpoint = association.remoteIp;
    record.severity = severity;
    record.categoryKey = category;
    record.categoryLabel = label;
    record.summary = summary;
    record.detail = detail;
    record.observedAtUtc = observedAt;
    record.sourceText = source.isEmpty() ? QStringLiteral("61850 服务公共门面") : source;
    record.metadata = metadata;
    if (category == QLatin1String("service"))
        record.metadata.insert(QStringLiteral("eventScope"), QStringLiteral("service"));
    record.metadata.insert(QStringLiteral("ied"), association.iedName);
    record.metadata.insert(QStringLiteral("networkLeg"), association.networkLeg);
    record.metadata.insert(QStringLiteral("accessPoint"), association.accessPoint);
    record.metadata.insert(QStringLiteral("associationId"), QString::number(association.associationId));
    if (matchesSession)
        record.metadata.insert(QStringLiteral("statisticsSegment"), m_sessions.value(association.associationId).value("statisticsSegment"));
    if (!record.sessionId.isEmpty())
        record.metadata.insert(QStringLiteral("sessionLabel"), QStringLiteral("%1 · 会话 %2 · %3")
            .arg(association.remoteIp, QString::number(association.associationId), record.sessionId.left(8)));
    m_mmsLogs.enqueueEvent(std::move(record));
}

void NetworkPageState::logMmsReportSummary(quint64 associationId)
{
    auto it = m_sessions.find(associationId);
    if (it == m_sessions.end()) return;
    auto &session = it.value();
    const auto count = session.value("submitted").toULongLong();
    if (count == session.value("loggedSubmitted").toULongLong()) return;
    PowerComm::Iec61850::AssociationInfo association{associationId, session.value("remoteIp").toString(),
        session.value("localIp").toString(), session.value("ied").toString(),
        session.value("leg").toString(), session.value("accessPoint").toString()};
    logMmsEvent(association, QStringLiteral("report"), QStringLiteral("Report 汇总"),
                QStringLiteral("当前统计段内已观察到 Report 提交累计 %1 次").arg(count),
                QStringLiteral("最近提交：%1。统计来自已接收的批量快照，可能不完整；提交仅表示进入本地发送路径，不能证明对端收到。")
                    .arg(session.value("lastAt").toString()), QStringLiteral("info"), {}, QStringLiteral("本机快照汇总"),
                {{QStringLiteral("eventKind"), QStringLiteral("reportSummary")}, {QStringLiteral("submittedCount"), QString::number(count)}, {QStringLiteral("lastSubmittedAt"), session.value("lastAt")}});
    session["loggedSubmitted"] = count;
}

void NetworkPageState::reportMmsStartupFailure(const QString &detail)
{
    if (m_serverStartupFailureReported || m_cancelingStartup || m_stoppingServices) return;
    m_serverStartupFailureReported = true;
    emit networkOperationFailed(QStringLiteral("61850 服务启动失败"), detail);
}

void NetworkPageState::launchServer(qintptr socket)
{
    if (!m_server) {
        m_server = new Server61850(this);
        connect(m_server, &Server61850::stateChanged, this, [this](Server61850::ServerState state) {
            if (!acceptsMmsEvents()) return;
            const QString stateText = state == Server61850::Starting ? QStringLiteral("服务启动中")
                : state == Server61850::Running ? QStringLiteral("服务已启动")
                : state == Server61850::Stopping ? QStringLiteral("服务停止中") : QStringLiteral("服务已停止");
            logMmsEvent({}, QStringLiteral("service"), QStringLiteral("服务"), stateText);
            if (m_cancelingStartup && state == Server61850::Running) {
                m_server->stopServer();
                emit changed(); return;
            }
            const QString startupFailure = state == Server61850::Stopped && m_serverStartupPending
                    && !m_cancelingStartup && !m_stoppingServices
                ? m_serverStartupErrorDetail : QString{};
            if (state == Server61850::Running) m_serverStartupFailed = false;
            if (state == Server61850::Running || state == Server61850::Stopped) {
                m_serverStartupErrorDetail.clear();
                m_serverStartupPending = false;
                m_serverStarting = false;
            }
            m_serverStatus = state == Server61850::Running ? QStringLiteral("服务端运行中")
                : state == Server61850::Starting ? QStringLiteral("服务端启动中…")
                : state == Server61850::Stopping ? QStringLiteral("服务端停止中…") : QStringLiteral("服务端已停止");
            if (state == Server61850::Stopping || state == Server61850::Stopped)
                m_masterReceiverSessions.clear();
            if (state == Server61850::Stopped) {
                for (const auto id : m_sessions.keys()) { logMmsReportSummary(id); archiveMmsSession(id, false); }
                m_network.stopTimeSync(); m_sessions.clear(); m_reportControls.clear(); emit sessionsChanged();
            }
            if (state == Server61850::Stopped || state == Server61850::Stopping) emit serviceStartupAborted();
            emit changed();
            if (!startupFailure.isEmpty()) reportMmsStartupFailure(startupFailure);
        });
        connect(m_server, &Server61850::errorOccurred, this, [this](const PowerComm::Error &error) {
            if (!acceptsMmsEvents()) return;
            // Queued model errors after a stop do not belong to a startup attempt.
            if (m_serverStartupPending) {
                // A startup warning can be followed by Running. Only present the
                // failure dialog once the server actually terminates startup.
                m_serverStartupErrorDetail = mmsErrorDetail(error);
                m_serverStartupFailed = true;
                m_failedConfigurationTarget = QStringLiteral("settings:1");
            }
            logMmsEvent({}, QStringLiteral("service"), QStringLiteral("服务"), QStringLiteral("服务错误"), mmsErrorDetail(error), QStringLiteral("error"), {}, {}, mmsErrorMetadata(error));
            setMessage(true, error.message); emit serviceStartupAborted(); emit changed();
        });
        connect(m_server,&Server61850::associationConnected,this,[this](const auto &a){
            if (!acceptsMmsEvents()) return;
            const auto previous = m_sessions.value(a.associationId);
            const bool refreshed = m_sessions.contains(a.associationId);
            if (refreshed) logMmsReportSummary(a.associationId);
            const bool sameIdentity = refreshed && previous.value("ied").toString() == a.iedName
                && previous.value("accessPoint").toString() == a.accessPoint
                && previous.value("leg").toString() == a.networkLeg
                && previous.value("remoteIp").toString() == a.remoteIp
                && previous.value("localIp").toString() == a.localIp;
            const auto logSession = sameIdentity ? previous.value("logSession").toString()
                : QUuid::createUuid().toString(QUuid::WithoutBraces);
            if (refreshed && !sameIdentity) { archiveMmsSession(a.associationId, false); m_reportControls.remove(a.associationId); }
            m_sessions[a.associationId]={{"id",QString::number(a.associationId)},{"ied",a.iedName},{"accessPoint",a.accessPoint},{"leg",a.networkLeg},{"remoteIp",a.remoteIp},{"localIp",a.localIp},{"logSession",logSession},{"connectedAt",sameIdentity ? previous.value("connectedAt") : QDateTime::currentDateTime().toString(Qt::ISODate)},{"updatedAt",QDateTime::currentDateTime()},{"statisticsSegment",QUuid::createUuid().toString(QUuid::WithoutBraces)},{"submitted",qulonglong(0)},{"last",""},{"lastAt",""}};
            if (projectMode() == QLatin1String(ProjectMode::kMasterStationPointMatch)) {
                // MMS can accept an association before the service reports Running.
                const auto state = m_server->state();
                if ((state == Server61850::Starting || state == Server61850::Running)
                    && masterReceiverAddresses(a.networkLeg).contains(a.remoteIp))
                    m_masterReceiverSessions.insert(a.associationId, a);
                else
                    m_masterReceiverSessions.remove(a.associationId);
            }
            logMmsEvent(a, QStringLiteral("association"), QStringLiteral("接入"),
                        refreshed ? QStringLiteral("接收方接入状态已刷新") : QStringLiteral("接收方已接入"),
                        refreshed ? QStringLiteral("Report 提交统计段已重置。") : QString(),
                        QStringLiteral("info"), {}, {}, {{QStringLiteral("eventKind"), refreshed
                            ? QStringLiteral("associationRefreshed") : QStringLiteral("associationConnected")}});
            emit sessionsChanged(); emit changed();
        });
        connect(m_server, &Server61850::associationDiagnostic, this, [this](const auto &diagnostic) {
            using namespace PowerComm::Iec61850;
            if (!acceptsMmsEvents()) return;
            if (diagnostic.kind == AssociationDiagnosticKind::RejectionsOmitted
                || diagnostic.kind == AssociationDiagnosticKind::DisconnectIndicationsOmitted) {
                const bool rejected = diagnostic.kind == AssociationDiagnosticKind::RejectionsOmitted;
                logMmsEvent({}, QStringLiteral("association"), QStringLiteral("连接"),
                            rejected ? QStringLiteral("部分接入拒绝事件未逐条记录") : QStringLiteral("部分协议栈断开指示未逐条记录"),
                            QStringLiteral("因事件过于密集，本次省略 %1 条；无法确定其具体会话或原因。")
                                .arg(diagnostic.omittedCount),
                            QStringLiteral("warning"), diagnostic.observedAt, {},
                            {{QStringLiteral("eventKind"), rejected ? QStringLiteral("rejectionsOmitted") : QStringLiteral("disconnectIndicationsOmitted")},
                             {QStringLiteral("eventScope"), QStringLiteral("service")},
                             {QStringLiteral("omittedCount"), QString::number(diagnostic.omittedCount)}});
                emit accessDetailsChanged();
                return;
            }
            QString reason, detail;
            switch (diagnostic.reason) {
            case AssociationDiagnosticReason::LocalAddressMismatch:
                reason = QStringLiteral("localAddressMismatch");
                detail = QStringLiteral("本端目标地址未匹配可用的 IED。");
                break;
            case AssociationDiagnosticReason::NetworkDisabled:
                reason = QStringLiteral("networkDisabled");
                detail = QStringLiteral("本端已禁用该 IED 的网络腿。");
                break;
            case AssociationDiagnosticReason::AcseReleaseIndication:
                reason = QStringLiteral("acseReleaseIndication");
                detail = QStringLiteral("协议栈报告 Release 指示；断开原因及主动方未知。");
                break;
            case AssociationDiagnosticReason::AcseAbortIndication:
                reason = QStringLiteral("acseAbortIndication");
                detail = QStringLiteral("协议栈报告 Abort 指示，可能由传输或协议异常产生；不能据此判定主动方或根因。");
                break;
            default:
                reason = QStringLiteral("unknown");
                detail = QStringLiteral("未提供更多原因。");
            }
            QString kind, summary, severity = QStringLiteral("info");
            switch (diagnostic.kind) {
            case AssociationDiagnosticKind::ConnectionRejected:
                kind = QStringLiteral("associationRejected"); summary = QStringLiteral("本端拒绝接入"); severity = QStringLiteral("warning");
                break;
            case AssociationDiagnosticKind::LocalAbortRequested:
                kind = QStringLiteral("localAbortRequested"); summary = QStringLiteral("本端请求中止连接");
                detail += QStringLiteral("请求中止不代表连接已断开，也不表示对端已收到。");
                break;
            case AssociationDiagnosticKind::DisconnectIndication:
                kind = QStringLiteral("disconnectIndication"); summary = QStringLiteral("协议栈报告断开指示");
                break;
            default:
                return;
            }
            logMmsEvent(diagnostic.association, QStringLiteral("association"), QStringLiteral("连接"),
                        summary, detail, severity, diagnostic.observedAt, {},
                        {{QStringLiteral("eventKind"), kind}, {QStringLiteral("reason"), reason}});
            emit accessDetailsChanged();
        });
        connect(m_server,&Server61850::associationDisconnected,this,[this](const auto &a){
            if (!acceptsMmsEvents()) return;
            if (!matchesMmsAssociation(m_sessions.value(a.associationId), a)) return;
            logMmsReportSummary(a.associationId);
            logMmsEvent(a, QStringLiteral("association"), QStringLiteral("接入"), QStringLiteral("接收方已断开"),
                        QStringLiteral("断开原因及主动方未由公共接口提供。"), QStringLiteral("info"), {}, {},
                        {{QStringLiteral("eventKind"), QStringLiteral("associationDisconnected")}});
            archiveMmsSession(a.associationId, true);
            m_masterReceiverSessions.remove(a.associationId);
            m_sessions.remove(a.associationId); m_reportControls.remove(a.associationId); emit sessionsChanged(); emit changed();
        });
        connect(m_server,&Server61850::reportControlStateChanged,this,[this](const auto &r){
            if (!acceptsMmsEvents()) return;
            if(!matchesMmsAssociation(m_sessions.value(r.association.associationId), r.association))return;
            auto &controls = m_reportControls[r.association.associationId];
            if (controls.contains(r.reportReference) && controls.value(r.reportReference) == r.reportEnabled) {
                emit sessionsChanged();
                return;
            }
            controls[r.reportReference]=r.reportEnabled;
            m_sessions[r.association.associationId]["updatedAt"] = r.changedAt.isValid() ? r.changedAt : QDateTime::currentDateTime();
            logMmsEvent(r.association, QStringLiteral("rcb"), QStringLiteral("报告控制块"),
                        r.reportEnabled ? QStringLiteral("RCB 已启用") : QStringLiteral("RCB 已停用"), r.reportReference,
                        QStringLiteral("info"), r.changedAt, {}, {{QStringLiteral("eventKind"), QStringLiteral("rcbStateChanged")}, {QStringLiteral("reportReference"), r.reportReference}, {QStringLiteral("reportEnabled"), r.reportEnabled}});
            emit sessionsChanged();
        });
        connect(m_server,&Server61850::trafficSnapshot,this,[this](const auto &snapshot){
            if (!acceptsMmsEvents()) return;
            for(const auto &r:snapshot.reports){
                auto it=m_sessions.find(r.association.associationId);if(it==m_sessions.end() || !matchesMmsAssociation(it.value(), r.association))continue;
                // Each traffic snapshot contains only reports since the previous snapshot.
                it.value()["submitted"]=it.value().value("submitted").toULongLong() + r.submittedCount;
                it.value()["last"]=r.lastSubmittedAt.toString("HH:mm:ss.zzz");
                it.value()["lastAt"]=r.lastSubmittedAt.toString("yyyy-MM-dd HH:mm:ss.zzz");
                it.value()["updatedAt"]=QDateTime::currentDateTime();
            }
            if(!snapshot.reports.isEmpty())emit sessionsChanged();
        });
        emit serverAvailable();
    }
    const auto &s = m_config.server;
    const auto bindings = mmsBindings(m_config, m_selectedIeds);
    QStringList enabled; QSet<QString> enabledNames;
    for (const auto &binding : bindings) {
        if (enabledNames.contains(binding.iedName)) continue;
        enabledNames.insert(binding.iedName); enabled << binding.iedName;
    }
    m_server->setScdFile(s.scdFile); m_server->setIedFilter(enabled); m_server->setIedBindings(bindings);
    m_server->setBatchedMonitoringEnabled(true);
    if (socket >= 0) m_server->setExternalListenSocket(socket);
    m_serverStartupErrorDetail.clear();
    m_serverStartupFailureReported = false;
    m_serverStartupPending = true;
    const auto result = m_server->startServer("0.0.0.0", s.mmsPort);
    if (!result) {
        // A rejected call did not start a server; no async failure is pending.
        m_serverStartupPending = false;
        m_serverStarting = false;
        m_serverStartupFailed = true;
        m_failedConfigurationTarget = QStringLiteral("settings:1");
        const auto detail = mmsErrorDetail(result.error());
        logMmsEvent({}, QStringLiteral("service"), QStringLiteral("服务"), QStringLiteral("服务启动失败"),
                    detail, QStringLiteral("error"), {}, {}, mmsErrorMetadata(result.error()));
        setMessage(true, result.error().message);
        m_network.stopTimeSync();
        emit serviceStartupAborted();
        reportMmsStartupFailure(detail);
    }
}
void NetworkPageState::stopServer()
{
    if (projectMode() == QLatin1String(ProjectMode::kStationRemoteCheck)) { stopAllServices(); return; }
    cancelStartup();
    emit serviceStartupAborted();
    if (projectMode()==QLatin1String(ProjectMode::kMasterStationPointMatch) || projectMode()==QLatin1String(ProjectMode::kSequenceForwarding)) { emit servicesStopRequested(); return; }
    m_imports->accounts()->invalidate(this);
    if (busy()) return;
    m_serverStartupFailed = false;
    m_serverStartupPending = false;
    if (m_server) m_server->stopServer();
    m_network.stopTimeSync(); m_timeSync.stopTimeSync(); m_clientNetwork.stopTimeSync(); m_timeSyncActive = false; emit changed();
}

void NetworkPageState::finishStopServices()
{
    m_stopDispatchFinished = true;
    m_masterReconnectEligible = false;
    for (auto *client : m_clients) if (client) client->setAutoReconnect(false);
    cancelStartup();
    m_failedConfigurationTarget.clear();
    m_invalidConfigurationTarget.clear();
    m_channelErrors.fill({});
    m_startupFailed = false;
    m_startupStatus = QStringLiteral("准备建立通道");
    m_startupDetail = QStringLiteral("通信已停止，可以重新建立通道。");
    emit serviceStartupAborted();
    m_imports->accounts()->invalidate(this);
    m_serverStartupFailed = false;
    m_serverStartupPending = false;
    m_communication.manualDisconnect();
    for (auto *client : m_clients) if (client) client->disconnect();
    if (m_server) m_server->stopServer();
    m_network.stopTimeSync(); m_timeSync.stopTimeSync(); m_clientNetwork.stopTimeSync(); m_timeSyncActive = false; emit changed();
}

quint64 NetworkPageState::requestInterrogation(int channel)
{
    if(channel<0 || channel>=max104Channels() || !m_config.client.channels[channel].enabled || !m_clients[channel])return 0;
    const auto request = m_clients[channel]->requestGeneralInterrogation();
    m_communication.interrogationSubmitted(channel, request);
    return request;
}
