#pragma once
#include "store/configuration/channelconfigrepository.h"
#include "communicationdiagnosticsstate.h"
#include "platform/network/common/receivernetworkplan.h"
#include "platform/network/common/qmlnetworkoperation.h"
#include "platform/network/common/managednetworkrecovery.h"
#include "platform/network/common/networkinterfacequery.h"
#include "ui/qml/models/networkiedmodel.h"
#include <powercomm/iec104/iec104client.h>
#include <powercomm/iec61850/iec61850server.h>
#include <QFutureWatcher>
#include <QDateTime>
#include <QVariantList>
#include <array>
#include <QMap>
#include <QJsonArray>
#include <QHash>
#include <QSortFilterProxyModel>

class ImportPageState;
class NetworkPageState final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QObject *communication READ communication CONSTANT)
    Q_PROPERTY(QObject *mmsLogs READ mmsLogs CONSTANT)
    Q_PROPERTY(bool parametersFrozen READ parametersFrozen NOTIFY changed)
    Q_PROPERTY(QVariantList sessions READ sessions NOTIFY sessionsChanged)
    Q_PROPERTY(QVariantList mmsDiagnosticSessions READ mmsDiagnosticSessions NOTIFY accessDetailsChanged)
    Q_PROPERTY(QVariantList mmsTriageScenes READ mmsTriageScenes CONSTANT)
    Q_PROPERTY(QVariantList accessIeds READ accessIeds NOTIFY accessDetailsChanged)
    Q_PROPERTY(QString accessServiceState READ accessServiceState NOTIFY accessDetailsChanged)
    Q_PROPERTY(QString projectMode READ projectMode NOTIFY changed)
    Q_PROPERTY(bool canOperate READ canOperate NOTIFY changed)
    Q_PROPERTY(bool canStopServices READ canStopServices NOTIFY canStopServicesChanged)
    Q_PROPERTY(bool channel104Supported READ channel104Supported NOTIFY changed)
    Q_PROPERTY(bool serverSupported READ serverSupported NOTIFY changed)
    Q_PROPERTY(bool ready READ ready NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool serverStarting READ serverStarting NOTIFY changed)
    Q_PROPERTY(bool active104 READ active104 NOTIFY changed)
    Q_PROPERTY(bool activeServer READ activeServer NOTIFY changed)
    Q_PROPERTY(bool servicesReady READ servicesReady NOTIFY changed)
    Q_PROPERTY(bool startupInProgress READ startupInProgress NOTIFY changed)
    Q_PROPERTY(bool cancelingStartup READ cancelingStartup NOTIFY changed)
    Q_PROPERTY(bool stoppingServices READ stoppingServices NOTIFY changed)
    Q_PROPERTY(QString failedConfigurationTarget READ failedConfigurationTarget NOTIFY changed)
    Q_PROPERTY(QString invalidConfigurationTarget READ invalidConfigurationTarget NOTIFY changed)
    Q_PROPERTY(bool startupFailed READ startupFailed NOTIFY changed)
    Q_PROPERTY(bool editingFailedConfiguration READ editingFailedConfiguration NOTIFY changed)
    Q_PROPERTY(QString startupStatus READ startupStatus NOTIFY changed)
    Q_PROPERTY(QString startupDetail READ startupDetail NOTIFY changed)
    Q_PROPERTY(bool protectsProject READ protectsProject NOTIFY changed)
    Q_PROPERTY(QVariantMap fields READ fields NOTIFY fieldsChanged)
    Q_PROPERTY(int channelCount READ channelCount NOTIFY changed)
    Q_PROPERTY(int max104Channels READ max104Channels NOTIFY changed)
    Q_PROPERTY(QVariantList channels READ channels NOTIFY changed)
    Q_PROPERTY(QVariantList channelDiagnostics READ channelDiagnostics NOTIFY channelDiagnosticsChanged)
    Q_PROPERTY(QVariantList interfaces READ interfaces NOTIFY interfacesChanged)
    Q_PROPERTY(QVariantList ieds READ ieds NOTIFY iedsChanged)
    Q_PROPERTY(int iedCount READ iedCount NOTIFY iedsChanged)
    Q_PROPERTY(QAbstractItemModel* iedModel READ iedModel CONSTANT)
    Q_PROPERTY(QVariantList receivers READ receivers NOTIFY receiversChanged)
    Q_PROPERTY(QVariantList devices READ devices NOTIFY devicesChanged)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(QString clientMessage READ clientMessage NOTIFY changed)
    Q_PROPERTY(QString serverMessage READ serverMessage NOTIFY changed)
    Q_PROPERTY(QString serverConnectionStatus READ serverConnectionStatus NOTIFY changed)
    Q_PROPERTY(QString serverConnectionPhase READ serverConnectionPhase NOTIFY changed)
    Q_PROPERTY(QString serverStatus READ serverStatus NOTIFY changed)
    Q_PROPERTY(QString timeSyncStatus READ timeSyncStatus NOTIFY changed)
    Q_PROPERTY(QString preview READ preview NOTIFY changed)
    Q_PROPERTY(bool recoveryPending READ recoveryPending NOTIFY changed)
    Q_PROPERTY(bool recoveryPreview READ recoveryPreview NOTIFY changed)
public:
    using RecoveryReader = std::function<ManagedNetworkRecoverySnapshot()>;
    using InterfaceReader = std::function<QVector<NetworkInterfaceInfo>()>;
    explicit NetworkPageState(ImportPageState *imports, RecoveryReader recoveryReader = {},
                              QmlNetworkOperation::Launcher launcher = {}, InterfaceReader interfaceReader = {});
    ~NetworkPageState() override;
    QObject *communication() { return &m_communication; }
    QObject *mmsLogs() { return &m_mmsLogs; }
    bool parametersFrozen() const;
    QVariantList sessions() const;
    const QHash<quint64, PowerComm::Iec61850::AssociationInfo> &masterReceiverSessions() const
    { return m_masterReceiverSessions; }
    QString masterReceiverIssue() const;
    QVariantList mmsDiagnosticSessions() const;
    QVariantList mmsTriageScenes() const;
    Q_INVOKABLE QVariantMap mmsTriage(const QString &ied, const QString &leg, const QString &logSession, const QString &sceneKey) const;
    Q_INVOKABLE bool copyMmsConclusion(const QString &ied, const QString &leg, const QString &logSession, const QString &sceneKey) const;
    Q_INVOKABLE bool navigateMmsEvidence(const QString &logSession, const QString &sceneKey);
    Q_INVOKABLE bool navigateMmsRejection(const QString &ied, const QString &leg);
    Q_INVOKABLE void showMmsDiagnostics() { emit mmsDiagnosticsRequested(); }
    QVariantList accessIeds() const;
    QString accessServiceState() const;
    QString projectMode() const;
    bool canOperate() const;
    bool canStopServices() const;
    bool channel104Supported() const;
    bool serverSupported() const;
    bool ready() const { return m_ready; }
    bool busy() const { return m_busy || m_loading || m_serverStarting; }
    bool serverStarting() const { return m_serverStarting; }
    bool active104() const;
    bool activeServer() const;
    bool servicesReady() const;
    bool startupInProgress() const { return m_startupStage != StartupStage::Idle; }
    bool cancelingStartup() const { return m_cancelingStartup; }
    bool stoppingServices() const { return m_stoppingServices; }
    bool startupFailed() const;
    QString failedConfigurationTarget() const;
    QString invalidConfigurationTarget() const { return m_invalidConfigurationTarget; }
    bool editingFailedConfiguration() const { return m_editFailedConfiguration; }
    QString startupStatus() const;
    QString startupDetail() const;
    bool protectsProject() const { return m_communication.logs()->exporting() || m_mmsLogs.exporting() || startupInProgress() || m_cancelingStartup || m_stoppingServices || m_busy || m_serverStarting || active104() || activeServer() || !m_preview.isEmpty(); }
    QVariantMap fields() const;
    int channelCount() const { return m_channelCount; }
    int max104Channels() const;
    QVariantList channels() const;
    QVariantList channelDiagnostics() const;
    QVariantList interfaces() const { return m_interfaces; }
    QVariantList ieds() const { return m_iedModel.snapshot(); }
    int iedCount() const { return m_iedModel.rowCount(); }
    QAbstractItemModel *iedModel() { return &m_iedFilter; }
    QVariantList receivers() const;
    QVariantList devices() const;
    QString message() const { return m_message; }
    QString clientMessage() const { return m_clientMessage; }
    QString serverMessage() const { return m_serverMessage; }
    QString serverConnectionStatus() const;
    QString serverConnectionPhase() const;
    QString serverStatus() const { return m_serverStatus; }
    QString timeSyncStatus() const { return m_timeSyncStatus; }
    QString preview() const { return m_preview; }
    bool recoveryPending() const { return m_recovery.needsRecovery(); }
    bool recoveryPreview() const { return m_restore && !m_preview.isEmpty(); }
    Q_INVOKABLE QString addressInputError(const QString &kind, const QString &text) const;
    Q_INVOKABLE void setField(const QString &key, const QVariant &value);
    Q_INVOKABLE void setFieldDraft(const QString &key, const QString &value);
    Q_INVOKABLE void addChannel();
    Q_INVOKABLE void removeChannel(int index);
    Q_INVOKABLE void setChannel(int index, bool enabled, const QString &ip);
    Q_INVOKABLE void setChannelDraft(int index, bool enabled, const QString &ip);
    Q_INVOKABLE void setReceiver(int index, const QString &key, const QString &value);
    Q_INVOKABLE void setReceiverDraft(int index, const QString &key, const QString &value);
    Q_INVOKABLE void addReceiver();
    Q_INVOKABLE void removeReceiver(int index);
    Q_INVOKABLE void addDevice(const QString &role);
    Q_INVOKABLE void removeDevice(const QString &id);
    Q_INVOKABLE void setCurrentDevice(const QString &id);
    Q_INVOKABLE void setDeviceField(const QString &id, const QString &key, const QVariant &value);
    Q_INVOKABLE void setDeviceFieldDraft(const QString &id, const QString &key, const QString &value);
    Q_INVOKABLE QVariantMap configurationDraft() const;
    Q_INVOKABLE bool applyConfigurationDraft(const QVariantMap &draft);
    Q_INVOKABLE void selectIed(const QString &name, bool enabled);
    Q_INVOKABLE void toggleAllIeds();
    Q_INVOKABLE void filterIeds(const QString &text, bool dualNetwork);
    Q_INVOKABLE void refreshInterfaces();
    Q_INVOKABLE void refreshRecovery();
    Q_INVOKABLE void connect104();
    Q_INVOKABLE void establishChannels();
    Q_INVOKABLE void editFailedConfiguration();
    Q_INVOKABLE bool canEditChannel(int index) const;
    Q_INVOKABLE void stopAllServices();
    Q_INVOKABLE void cancelEstablishChannels();
    Q_INVOKABLE void disconnect104();
    Q_INVOKABLE void startServer();
    Q_INVOKABLE void stopServer();
    void finishStopServices();
    Q_INVOKABLE void confirmNetwork(bool accepted);
    Q_INVOKABLE void restoreNetwork();
    quint64 requestInterrogation(int channel);
    PowerComm::Iec104::Iec104Client *currentClient() const;
    PowerComm::Iec61850::Iec61850Server *server() const { return m_server; }
signals:
    void mmsDiagnosticsRequested();
    void configurationSaved();
    void settingsSaveFinished(const QString &error, bool projectChanged);
    void serviceStartupStarted();
    void serviceStartupAborted();
    void configurationInvalid(bool serverSection);
    void networkOperationFailed(const QString &title, const QString &message);
    void sessionsChanged();
    void accessDetailsChanged();
    void serverAvailable();
    void currentInitializationComplete();
    void servicesStopRequested();
    void canStopServicesChanged();
    void currentFrame(const QByteArray &raw, bool sent);
    void currentEvent(const QString &event);
    void channelDiagnosticsChanged();
    void channelSample(int channel, const PowerComm::Iec104::PointSample &sample);
    void channelSampleWithReceipt(int channel, const PowerComm::Iec104::PointSample &sample,
                                  const QDateTime &receivedAt);
    void channelInterrogationFinished(int channel, quint64 requestId, bool success, const QString &reason);
    void channelYx(int channel, quint32 ioa, bool value, quint8 quality, const QDateTime &timestamp);
    void channelYc(int channel, quint32 ioa, float value, quint8 quality, const QDateTime &timestamp);
    void currentYx(quint32 ioa, bool value, quint8 quality, const QDateTime &timestamp);
    void currentYc(quint32 ioa, float value, quint8 quality, const QDateTime &timestamp);
    void changed();
    void interfacesChanged();
    void fieldsChanged();
    void iedsChanged();
    void receiversChanged();
    void devicesChanged();
    void currentSample(const PowerComm::Iec104::PointSample &sample);
    void currentSampleWithReceipt(const PowerComm::Iec104::PointSample &sample,
                                  const QDateTime &receivedAt);
private:
    void archiveMmsSession(quint64 associationId, bool disconnectObserved);
    bool acceptsMmsEvents() const;
    bool hasConnectedMmsReceiver() const;
    QStringList masterReceiverAddresses(const QString &leg) const;
    void logMmsEvent(const PowerComm::Iec61850::AssociationInfo &association,
                     const QString &category, const QString &label, const QString &summary,
                     const QString &detail = {}, const QString &severity = QStringLiteral("info"),
                     const QDateTime &observedAt = {}, const QString &source = {},
                     const QVariantMap &metadata = {});
    void logMmsReportSummary(quint64 associationId);
    void updateField(const QString &key, const QVariant &value, bool notify);
    void updateChannel(int index, bool enabled, const QString &ip, bool notify);
    void updateReceiver(int index, const QString &key, const QString &value, bool notify);
    void appendReceiver();
    bool loadDevices();
    void projectDevices(bool notify = true);
    void projectSwitchInterface();
    void updateDeviceField(const QString &id, const QString &key, const QVariant &value, bool notify);
    void serializeDevices();
    QString receiverNetworkForSave() const;
    bool deviceEditable() const;
    void refreshIedRows();
    void scheduleChannelDiagnostics();
    void reload();
    void save(bool serverSection, bool startupAuthorized = false, bool serverPlanPrepared = false);
    void advanceStartup();
    void connect104Clients();
    void start104Network();
    QVector<NetworkStaticConfiguration::Settings> clientNetworkSettings() const;
    void start104ClientsOrTimeSync();
    void startServerOrIndependentTimeSync();
    bool requiresIndependentTimeSync() const;
    QString availableTimeSyncSide(const QString &side) const;
    QString resolveTimeSync(Iec61850TimeSyncConfig *config) const;
    void cancelStartup();
    void cancelStartupOperation();
    void settleChannelOperation();
    bool clientChannelsReady() const;
    bool clientsConnecting() const;
    QString validate104();
    QString channelConfigurationTarget(int channel) const;
    QString networkCardConflict() const;
    QString prepareServer();
    void launchServer(qintptr socket);
    void reportMmsStartupFailure(const QString &detail);
    void applySnapshot(const ChannelConfigSnapshot &snapshot);
    bool editable(bool serverSection) const;
    void setMessage(bool serverSection, const QString &message);
    void setLoadMessage(const QString &message);
    CommunicationDiagnosticsState m_communication;
    CommunicationLogController m_mmsLogs;
    QTimer m_mmsSummaryTimer;
    QString m_mmsProjectDirectory;
    QString m_mmsRunDirectory;
    ImportPageState *m_imports;
    NetworkIedModel m_iedModel;
    QSortFilterProxyModel m_iedFilter;
    ChannelConfigSnapshot m_config;
    Iec61850ReceiverConfig m_receivers;
    QVariantList m_devices;
    QString m_currentDeviceId;
    QString m_sntpSide = QStringLiteral("other");
    ReceiverNetworkPlan m_plan;
    Iec61850TimeSyncConfig m_sync;
    QmlNetworkOperation m_clientNetwork;
    QmlNetworkOperation m_network;
    QmlNetworkOperation m_timeSync;
    RecoveryReader m_recoveryReader;
    InterfaceReader m_interfaceReader;
    ManagedNetworkRecoverySnapshot m_recovery;
    QFutureWatcher<ChannelConfigSnapshot> m_loader;
    QFutureWatcher<QString> m_saver;
    QFutureWatcher<QString> m_settingsSaver;
    ChannelConfigSnapshot m_settingsPreviousConfig;
    QStringList m_settingsPreviousIeds;
    std::array<QString, 4> m_settingsPreviousErrors{};
    std::array<QDateTime, 4> m_settingsPreviousTx{}, m_settingsPreviousRx{};
    quint64 m_settingsSaveGeneration = 0;
    std::array<PowerComm::Iec104::Iec104Client *, 4> m_clients{};
    std::array<QDateTime, 4> m_connectedAt{};
    std::array<QDateTime, 4> m_lastTx{};
    std::array<QDateTime, 4> m_lastRx{};
    std::array<QString, 4> m_channelErrors{};
    bool m_channelDiagnosticsPending = false;
    PowerComm::Iec61850::Iec61850Server *m_server = nullptr;
    QVariantList m_interfaces;
    QMap<quint64,QVariantMap> m_sessions;
    QHash<quint64, PowerComm::Iec61850::AssociationInfo> m_masterReceiverSessions;
    QVariantList m_mmsSessionHistory;
    QDateTime m_mmsObservedAt;
    QHash<quint64,QHash<QString,bool>> m_reportControls;
    QStringList m_selectedIeds;
    QString m_message, m_preview;
    QString m_clientMessage, m_serverMessage;
    QString m_serverStatus = QStringLiteral("服务端未启动");
    QString m_timeSyncStatus = QStringLiteral("未启用 · 使用本地时钟");
    bool m_lastFrozen=false;
    enum class StartupStage { Idle, Network104, Server, Clients };
    StartupStage m_startupStage = StartupStage::Idle;
    QString m_failedConfigurationTarget;
    QString m_invalidConfigurationTarget;
    bool m_startupFailed = false;
    bool m_cancelingStartup = false, m_stoppingServices = false, m_stopDispatchFinished = false;
    bool m_masterReconnectEligible = false;
    bool m_editFailedConfiguration = false;
    bool m_saveStartup = false;
    bool m_startServerAfterNetwork = false;
    bool m_combinedStartup = false, m_combined104Applied = false, m_combinedSyncPending = false;
    bool m_combined104Only = false, m_combined104OnlyApplied = false;
    bool m_timeSyncActive = false;
    QJsonObject m_applied104;
    QJsonArray m_applied104Batch;
    QString m_startupStatus = QStringLiteral("准备建立通道");
    QString m_startupDetail = QStringLiteral("配置自动保存，全部就绪后进入数据模拟。");
    bool m_serverStartupFailed = false;
    bool m_serverStartupPending = false;
    QString m_serverStartupErrorDetail;
    bool m_serverStartupFailureReported = false;
    bool m_serverStarting = false;
    bool m_ready = false, m_busy = false, m_loading = false, m_saveServer = false, m_restore = false;
    int m_channelCount = 1;
    quint64 m_generation = 0, m_loadGeneration = 0;
};
