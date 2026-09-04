#pragma once
#include "pointmatch/common/core/pointmatchtransport.h"
#include "simulation/core/iec61850gisummary.h"
#include "platform/network/common/iec61850networkhealth.h"

#include <QObject>
#include <QList>
#include <QMap>
#include <QSet>
#include <QElapsedTimer>
#include <functional>
#include <memory>
#include "integration/powercomm/communicationfacades.h"
#include "platform/network/common/iec61850clientreadinesspolicy.h"
#include <powercomm/iec61850/gse/goosetypes.h>
#include "integration/powercomm/dataparsers.h"
#include "integration/powercomm/communicationinfo.h"

class Simu61850Model;
class Simu61850FilterProxy;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QRadioButton;
class QSplitter;
class QStandardItemModel;
class QTableView;
class QTableWidget;
class QTimer;
class QEvent;
class QThread;
class QTreeView;
class QWidget;
class FramePreviewWidget;
class CommunicationEventWidget;
namespace PowerComm::Iec61850::Goose { class GooseEngine; }

/// 61850 模拟页面控件绑定。
///
/// Controller 仅依赖这组公共控件，不再依赖 MainWindow 的生成 UI 类型；主界面和
/// 独立工具分别组装绑定，即可共享同一套交互与通信编排。
struct Simu61850View
{
    QPushButton *start = nullptr;
    QPushButton *stop = nullptr;
    QPushButton *query = nullptr;
    QPushButton *refresh = nullptr;
    QPushButton *resetAll = nullptr;
    QPushButton *resetYx = nullptr;
    QPushButton *sendAll = nullptr;
    QPushButton *autoStart = nullptr;
    QPushButton *autoStop = nullptr;
    QComboBox *iedFilter = nullptr;
    QComboBox *typeFilter = nullptr;
    QComboBox *fcFilter = nullptr;
    QLabel *stats = nullptr;
    QLabel *status = nullptr;
    QLabel *localIp = nullptr;
    QLineEdit *iedSearch = nullptr;
    QLineEdit *search = nullptr;
    QLineEdit *period = nullptr;
    QLineEdit *step = nullptr;
    QLineEdit *minimum = nullptr;
    QLineEdit *maximum = nullptr;
    CommunicationEventWidget *events = nullptr;
    FramePreviewWidget *frames = nullptr;
    QRadioButton *periodic = nullptr;
    QRadioButton *random = nullptr;
    QRadioButton *sine = nullptr;
    QSplitter *mainSplitter = nullptr;
    QSplitter *bottomSplitter = nullptr;
    QTableView *points = nullptr;
    QTreeView *iedTree = nullptr;
    QTableWidget *clientSessions = nullptr;

    bool isComplete() const;
};

// （IEC61850 Server）控制器
// 职责：管理 61850 服务、点表模型/代理、IED 树及对点工作页 下半部分 UI 联动；
//       通信与数据逻辑由 Ported61850Server / Simu61850Model 承担，本类仅做 UI 编排。
class Simu61850Controller : public QObject
{
    Q_OBJECT
public:
    enum class Mode { Project, Standalone };

    explicit Simu61850Controller(const Simu61850View &view, QWidget *window,
                                 Mode mode = Mode::Project);
    ~Simu61850Controller() override;

    void init();                     // 创建模型/代理并绑定信号；协议服务在启动时按需创建
    void reloadFromDB();             // 重新加载点表并刷新视图（打开工程/导入后调用）
    void shutdown();                 // 停服务、清点表与下拉（关闭工程时调用）
    /// 应用退出时同步等待协议线程结束；失败时保留对象，避免跨线程强制释放。
    bool shutdownAndWait(int timeoutMs = 10000);
    void refreshIpLabels();          // 刷新本机/远动 IP 标签（切换页面/通道时调用）
    void setScdFile(const QString &path); // 同步当前 SCD 文件路径（供状态栏显示）
    void setStandaloneScd(const QString &path, const QVector<IEDInfo> &ieds);
    void setStandaloneEndpoint(const QString &ip, quint16 port);
    void setStandaloneSelectedIeds(const QStringList &iedNames);
    /// 设置独立工具使用的网络侧；单网仅发布当前侧，双网同时发布 A/B 地址。
    void setStandaloneNetworkMode(bool useBNetwork, bool dualNetworkEnabled);
    /// 设置服务运行期要持续监测的 A/B 承载网卡与本机服务地址。
    void setNetworkMonitorTargets(
        const QVector<Iec61850NetworkMonitorTarget> &targets);
    /// 非空表示服务仍运行但网络已降级或全部中断。
    QString networkFaultStatus() const;
    /// 独立工具启动按钮的前置编排；处理器负责在异步网络设置成功后调用 startServer()。
    void setStandaloneStartHandler(std::function<void()> handler);
    void setProjectStartHandler(std::function<void()> handler);
    /// 仅由网络应用成功回调调用，避免再次分派到网络设置入口。
    void startServerAfterNetworkApply();
    bool isServerRunning() const;    // 供"模拟值"列编辑委托判断
    /// 启动和停止过程中也不允许提交接收方身份变更。
    bool isServerActive() const;
    bool isServerStopping() const { return m_serverStopping; }

    /// 在线 MMS 客户端数（对点面板链路状态用）
    int clientCount() const;

    /// 累计 Report 数（对点面板链路状态用）
    int reportCount() const;
    /// 当前工程的远动机/监控后台报告就绪策略是否满足。
    bool hasRequiredReportReceivers() const;
    /// 仅检查目标 IED 的 Association；Reference/类型错误仍交给逐点执行记录失败。
    bool isPointChannelReady(const QString &ref, int pointType) const;
    /// 通道建立页使用的角色级汇总状态；一个角色可对多个 IED 建立独立 Association。
    QString clientReceiverStatus(Iec61850ClientRole role) const;
    QString clientReceiverStatusForIp(const QString &ip) const;
    /// 刷新已保存的 Client 身份配置；报告接收方配置保存后调用。
    void reloadClientReadinessConfig();

    /// 按 reference 模拟遥信变位（供自动对点引擎发送；找不到点返回 false）
    bool simulateYX(const QString &ref, bool on, quint8 quality = 0,
                    const QDateTime &timestamp = {});

    /// 按 reference 模拟遥测值（供自动对点引擎发送；找不到点返回 false）
    bool simulateYC(const QString &ref, double value, quint8 quality = 0,
                    const QDateTime &timestamp = {});

    /// 读取当前遥信状态；普通点来自模型镜像，网关伪点来自已确认的网络控制状态。
    bool readYXValue(const QString &ref, bool &value) const;

    /// 正式转发前检查目标 IED association、Reference、P6 节点和目标类型。
    bool isPointReady(const QString &ref, int pointType, bool checkProtocolModel = true) const;
    /// 返回点位、类型、目标 IED Association 等具体未就绪原因。
    PointMatchReadiness pointReadiness(const QString &ref, int pointType,
                                       bool checkProtocolModel = true) const;
    /// 顺序转发专用的异步入口；确认协议写入后再同步页面模型。
    quint64 requestUpdate(const QString &ref, int pointType, const QVariant &value,
                          const QDateTime &timestamp);
    void cancelUpdate(quint64 requestId);

    /// 由通道建立页触发服务启动/由顶栏触发服务停止。
    void setExternalListenSocket(qintptr socketDescriptor);
    void startServer();
    void stopServer();

    /// 用 SCD 提取的 DOI 描述刷新点表名称列（仅初次加载 SCD 后调用）
    void applyP6DescsToModel();

signals:
    void updateFinished(quint64 requestId, PointMatchTransport::UpdateResult result);
    void updateDelayed(quint64 requestId);
    /// 转发真实 Server 状态与远动客户端数量，供通道建立页显示运行态。
    void serverStateChanged(Ported61850Server::ServerState state);
    void clientCountChanged(int count);
    /// Association 连接状态或 Client 身份配置改变时通知业务引擎重查链路。
    void reportReadinessChanged();
    /// 会话内 RptEna/RCB 状态汇总刷新完成；仅供界面更新接收方会话信息。
    void clientSessionStateChanged();
    /// A/B 网卡掉线、地址丢失或恢复时发出；服务本身不因瞬时链路故障强制停止。
    void networkHealthChanged(const QString &status, bool healthy);
    /// 远动 MMS Write 落地（供自动对点引擎下行验证）
    void mmsWriteReceived(const QString &ref, const QVariant &value);

private slots:
    void onStart();
    void onStop();
    void onTableDoubleClicked(const QModelIndex &index);
    void onTableContextMenu(const QPoint &pos);
    void onFilterChanged();
    void onIedClicked(const QModelIndex &index);
    void onServerStateChanged(Ported61850Server::ServerState state);
    void onAssociationConnected(
        const PowerComm::Iec61850::AssociationInfo &association);
    void onAssociationDisconnected(
        const PowerComm::Iec61850::AssociationInfo &association);
    void onReportControlStateChanged(
        const PowerComm::Iec61850::ReportControlState &state);
    void onReportSubmitted(const PowerComm::Iec61850::ReportDispatchInfo &dispatch);
    void onTrafficSnapshot(const PowerComm::Iec61850::ServerTrafficSnapshot &snapshot);
    /// 总召为批量报告：展示开始/完成摘要，并为有界报文预览提供功能边界。
    void onGeneralInterrogationStarted(const QString &reportReference, int itemCount);
    void onGeneralInterrogationFinished(const QString &reportReference, int segmentCount,
                                        int itemCount, qint64 elapsedMs);
    void onReportSent(const QString &ied, const QString &ref);
    void onPointChanged(const QString &ied, const QString &ref,
                        const QVariant &value, quint8 quality,
                        const QDateTime &timestamp);
    /// MMS 工作线程的写/遥控落地请求：主线程落地点表并回写 P6 模型
    void onMmsWriteRequested(const QString &p6Ref, const QVariant &value);
    void onAutoStart();
    void onAutoStop();
    void onAutoTick();
    void onResetAllYX();
    void onResetAllValues();

private:
    /// 查询工程 Store，并把转换后的值快照交给 Model。
    void loadProjectPoints(int projectId);
    void appendEvent(const QString &event);
    void updateStatusBar();
    void updateStatsBar();
    void populateIedTree();
    /// 运行时解析 SCD 提取 DOI 描述（与客户端 .cid 解析同源，带缓存）
    QMap<QString, QString> loadScdDoDescs();
    /// 按服务状态 + 客户端连接刷新 IED 树"状态"列与点表行灰显
    void updateIedTreeStatus();
    /// 刷新逐 association 的连接、RCB、RptEna 与报告提交状态。
    void updateClientSessionTable();
    /// 报文列表右键菜单：复制、按功能筛选、导出当前可见报文、清空。
    void setupFrameListContextMenu();
    /// 接入和 Report/RCB 状态合并刷新；连接准入及点运行态仍立即更新。
    void scheduleClientSessionTableRefresh();
    void refreshAssociationPointState(const QString &iedName);
    QVector<Iec61850ClientReceiverSession> clientReceiverSessions() const;
    /// 是否有 Report/GOOSE 接收方：服务运行且（有客户端连接或 GOOSE 发布中）
    bool hasActiveReceiver() const;
    /// 按服务/连接状态刷新操作按钮可用性（无接收方时禁用批量与自动模拟）
    void updateActionButtons();
    /// 是否已配置本机监听 IP（启动按钮可用性依据）
    bool hasIpConfig() const;
    /// 当前点是否允许模拟：MMS 模式要求所属 IED 在线，GOOSE 运行时允许广播变位。
    bool isPointOperable(int row) const;
    /// 当前点是否属于已启动的任一 GOOSE DataSet。
    bool isGoosePoint(const QString &reference) const;
    /// 启动受理后模态等待 SCD 加载完成：加载期间弹不定进度条阻止界面操作；
    /// 失败时统一在此弹错（m_lastStartError）
    void waitForServerReady(const QString &ip, int port);
    /// 底层 MMS/P61850 使用进程级全局状态，服务只能按需创建且同一时刻仅有一个实例。
    bool ensureServer();
    /// 异步关停；工作线程真正退出后才释放全局协议栈实例。
    void releaseServer();
    void beginServerPerformanceTrace(const QString &listenIp, int port,
                                     int selectedIedCount, int bindingCount);
    void failServerPerformanceTrace(const QString &reason);
    void beginServerStopPerformanceTrace(const QString &trigger);
    void finishServerStopPerformanceTrace(bool completed);
    bool askYCValue(int row, const QString &title, double *outValue = nullptr);
    // 点表列宽自适应：resizeColumnsToContents 后再给每列加宽（QSS 有 padding，防内容截断）
    void autoResizeTableColumns();
    /// 窗口首个 Show 事件后设置拆分器默认宽度（IED 树 240px）；此前窗口未布局，宽度不可靠
    bool eventFilter(QObject *obj, QEvent *ev) override;
    void apply61850SplitterDefault();
    bool m_61850SplitterApplied = false;
    /// MMS 遥控/遥调等落地后定位并选中点表对应行（被过滤隐藏时先重置过滤）
    void highlightPointRow(int modelRow);
    void startNetworkMonitor();
    void stopNetworkMonitor();
    void pollNetworkHealth();
    void applyNetworkHealth(const Iec61850NetworkHealth &health,
                            bool initialSample = false);

    // GOOSE 仿真：启动/停止（依赖 SCD 中的 GSEControl 与 Communication/GSE）
    void startGoose(bool gooseEnabled, const QString &netcard);
    void stopGoose();

    Simu61850View m_view;
    QWidget *m_window;
    Mode m_mode = Mode::Project;
    QString m_scdFile;
    QVector<IEDInfo> m_standaloneIeds;
    QStringList m_standaloneSelectedIeds;
    bool m_standaloneUseBNetwork = false;
    bool m_standaloneDualNetworkEnabled = false;
    QString m_standaloneIp = QStringLiteral("0.0.0.0");
    quint16 m_standalonePort = 102;
    qintptr m_externalListenSocket = -1;

    // SCD DOI 描述缓存（SCD 文件未变时跳过重复解析）
    QString m_cachedScdDescFile;
    QMap<QString, QString> m_scdDescCache;

    // 异步启动（工作线程加载 SCD/初始化栈）：GOOSE 等 MMS 运行后再启动
    bool m_goosePending = false;
    QString m_pendingGooseNetcard;
    QString m_lastStartError;
    std::function<void()> m_standaloneStartHandler;
    std::function<void()> m_projectStartHandler;
    bool m_projectNetworkAuthorized = false;

    std::unique_ptr<Ported61850Server> m_server;
    // 底层构造即拥有工作线程，直到 shutdownFinished 才允许创建下一实例。
    bool m_serverStopping = false;
    Simu61850Model *m_model = nullptr;
    Simu61850FilterProxy *m_proxy = nullptr;
    QStandardItemModel *m_iedModel = nullptr;
    QMap<quint64, PowerComm::Iec61850::AssociationInfo> m_clientAssociations;
    QMap<quint64, QSet<QString>> m_clientReportControls;
    QMap<quint64, quint64> m_clientSubmittedReportCounts;
    QMap<quint64, QDateTime> m_clientLastReportTimes;
    /// 会话表使用稳定 Association 行，报告流量只更新计数列；隐藏页延迟到显示时刷新。
    QList<quint64> m_clientSessionRowIds;
    bool m_clientSessionRowsDirty = true;
    bool m_clientSessionStatsDirty = true;
    QSet<quint64> m_clientSessionStateDirtyIds;
    int m_pendingReportControlEnabledCount = 0;
    int m_pendingReportControlDisabledCount = 0;
    Iec61850GiSummaryAccumulator m_giSummaryAccumulator;
    Iec61850ClientReadinessConfig m_clientReadinessConfig;
    /// 活跃总召报告集合，用于事件摘要和兼容逐帧模式下的功能标注。
    QSet<QString> m_activeGiReports;
    bool m_forwardUpdateInProgress = false;
    void bindAsyncUpdates();
    struct PendingUpdate {
        QString reference;
        int pointType = 0;
        QVariant value;
        QDateTime timestamp;
    };
    QHash<quint64, PendingUpdate> m_pendingUpdates;
    /// Gate 网络异常伪点不在 SCD 模型中，单独保存协议确认后的当前值。
    QHash<QString, bool> m_gatewayNetworkValues;
    bool m_applyingConfirmedUpdate = false;
    bool m_handlingMmsWrite = false;
    QSet<quint64> m_inboundUpdateRequests;
    bool m_forwardUpdateSucceeded = false;
    QTimer *m_autoTimer = nullptr;
    QTimer *m_clientSessionRefreshTimer = nullptr;
    QTimer *m_networkMonitorTimer = nullptr;
    QVector<Iec61850NetworkMonitorTarget> m_networkMonitorTargets;
    Iec61850NetworkHealth m_networkHealth;
    Iec61850NetworkHealth m_pendingNetworkHealth;
    int m_pendingNetworkHealthSamples = 0;
    bool m_connectionViewDirty = false;
    QString m_performanceServerSessionId;
    QElapsedTimer m_serverStartPerformanceClock;
    QElapsedTimer m_serverRuntimePerformanceClock;
    QElapsedTimer m_serverStopPerformanceClock;
    QHash<quint64, qint64> m_associationConnectedAtMs;
    qint64 m_previousAssociationConnectedMs = -1;
    quint64 m_associationConnectionSequence = 0;
    QElapsedTimer m_trafficSummaryClock;
    quint64 m_receivedFrames = 0;
    quint64 m_sentFrames = 0;
    quint64 m_submittedReports = 0;
    quint64 m_omittedFramePreviews = 0;
    int m_autoRow = -1;
    int m_autoTick = 0;
    double m_autoStep = 1.0;
    double m_autoMin = 0.0;
    double m_autoMax = 300.0;

    PowerComm::Iec61850::Goose::GooseEngine *m_goose = nullptr;
    QThread *m_gooseThread = nullptr;
    bool m_gooseRunning = false;
    quint32 m_goosePublishedCount = 0;
    quint32 m_gooseReceivedCount = 0;
    QVector<PowerComm::Iec61850::Goose::GooseChannel> m_gooseChannels;
    // 各 GOOSE 控制块最近一次接收的 stNum（仅 stNum 变化时记日志，避免心跳刷屏）
    QMap<QString, quint32> m_gooseLastStNum;

    // SCD 解析结果缓存：SCD 文件未变时跳过重复 DOM 解析，直接复用
    QString m_cachedScdFile;
    QVector<GseControl> m_cachedGcb;
    CommunicationInfo m_cachedComm;
};
