#pragma once

#include <QObject>
#include <QDateTime>
#include <QTimer>
#include <array>
#include "integration/powercomm/communicationfacades.h"

class Simu104Model;
class Simu104FilterProxy;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QRadioButton;
class QSplitter;
class QTableView;
class QWidget;
class CommunicationEventWidget;
class FramePreviewWidget;

/// IEC 104 模拟页所需的最小控件集合，由应用组装层提供。
struct Simu104View
{
    QPushButton *btn_simu104_connect = nullptr;
    QPushButton *btn_simu104_disconnect = nullptr;
    QPushButton *btn_simu104_gi = nullptr;
    QPushButton *btn_simu104_query = nullptr;
    QPushButton *btn_simu104_reconnect = nullptr;
    QPushButton *btn_simu104_refresh = nullptr;
    QPushButton *btn_simu104_reset = nullptr;
    QPushButton *btn_simu104_testframe = nullptr;
    QPushButton *btn_simu104_timesync = nullptr;
    QPushButton *btn_simu104_yk_cancel = nullptr;
    QPushButton *btn_simu104_yk_exec = nullptr;
    QPushButton *btn_simu104_yk_preset = nullptr;
    QPushButton *btn_simu104_yt_cancel = nullptr;
    QPushButton *btn_simu104_yt_exec = nullptr;
    QPushButton *btn_simu104_yt_preset = nullptr;
    QCheckBox *chk_simu104_yk_offset = nullptr;
    QCheckBox *chk_simu104_yt_offset = nullptr;
    QComboBox *cmb_simu104_ied = nullptr;
    QComboBox *cmb_simu104_type = nullptr;
    QComboBox *cmb_simu104_yk_ioa = nullptr;
    QComboBox *cmb_simu104_yt_ioa = nullptr;
    QLabel *lbl_simu104_connstatus = nullptr;
    QLabel *lbl_simu104_ip = nullptr;
    QLabel *lbl_simu104_online = nullptr;
    QLabel *lbl_simu104_remoteip = nullptr;
    QLabel *lbl_simu104_txrx = nullptr;
    QLineEdit *le_simu104_search = nullptr;
    CommunicationEventWidget *lsw_simu104_events = nullptr;
    FramePreviewWidget *lsw_simu104_frames = nullptr;
    QRadioButton *rdo_simu104_control_close = nullptr;
    QSplitter *sp_simu104_bottom = nullptr;
    QDoubleSpinBox *spb_simu104_control_val = nullptr;
    QTableView *tbv_simu104 = nullptr;
};

// （IEC104 主站）控制器
// 职责：管理 104 客户端、点表模型/代理及对点工作页 上半部分 UI 联动；
//       通信与数据逻辑由 Iec104Client / Simu104Model 承担，本类仅做 UI 编排。
class Simu104Controller : public QObject
{
    Q_OBJECT
public:
    explicit Simu104Controller(const Simu104View &view, QWidget *window);
    ~Simu104Controller() override;

    void init();                     // 创建客户端/模型/代理并绑定信号（initPointCheckPage 调用）
    void reloadFromDB();             // 重新加载点表并刷新视图（打开工程后调用）
    void shutdown();                 // 断开连接并清空点表（关闭工程时调用）
    void refreshIpLabels();          // 刷新本机/远动 IP 标签（切换页面时调用）
    bool isClientConnected() const;  // 104 客户端是否已连接（对点引擎链路检查用）
    bool anyChannelActive() const;
    int asduAddress() const;         // 当前通道公共地址（映射准入校验用）

    /// 下发遥控：选择+执行（对点引擎下行用；未连接返回 false）
    bool sendRemoteControl(int ioa, bool close);

    /// 下发遥调：预置+执行设定值（对点引擎下行用；未连接返回 false）
    bool sendSetpoint(int ioa, double value);

    /// 由通道建立页触发实际连接/由顶栏触发断开。
    void connectChannel();
    void disconnectChannel();

signals:
    /// 转发真实 IEC 104 客户端状态，供通道建立页同步正式连接状态。
    void channelStateChanged(int channel, Iec104Client::ConnState state);
    void clientStateChanged(Iec104Client::ConnState state);
    /// 收到遥信（对点引擎订阅：IOA/值/品质/时标）
    void yxReceived(quint32 ioa, bool value, quint8 quality, const QDateTime &ts = {});
    /// 收到遥测（对点引擎订阅：IOA/值/品质/时标）
    void ycReceived(quint32 ioa, float value, quint8 quality, const QDateTime &ts = {});
    /// 104 服务端完成全部初始化数据发送（被动标志，不由本客户端发总召触发）。
    void initializationComplete();

private slots:
    void onConnect();
    void onDisconnect();
    void onReconnect();
    void onGI();
    void onTimeSync();
    void onTestFrame();
    void onLinkReset();
    void onYkPreset();
    void onYkExecute();
    void onYkCancel();
    void onYtPreset();
    void onYtExecute();
    void onYtCancel();
    void onTableDoubleClicked(const QModelIndex &index);
    void onTableContextMenu(const QPoint &pos);
    void onClientEvent(const QString &event);
    void onClientStateChanged(Iec104Client::ConnState state);
    void onCommandFinished(quint8 type, quint32 ioa, bool ok,
                           const QString &desc, bool sequenced);
    void onYXReceived(quint32 ioa, bool value, quint8 quality, const QDateTime &ts = {});
    void onYCReceived(quint32 ioa, float value, quint8 quality, const QDateTime &ts = {});
    void onFilterChanged();

private:
    /// 查询工程 Store，并把转换后的值快照交给 Model。
    void loadProjectPoints(int projectId);
    void appendEvent(const QString &event);
    /// 定位收到数据对应的源模型行；若被筛选隐藏则恢复全部筛选后再选中。
    void selectPointRow(int ioa, int pointType);
    void sendControl(bool preset, bool yt);
    void sendCancel(bool yt);
    /// 用点表中的遥控/遥调点填充 遥控/遥调 IOA 下拉框（未打开工程时清空）
    void reloadControlPointCombos();
    /// 勾选南瑞段偏移时确认未发生双重偏移（来自点表选择/手输均提示），返回 true 表示继续
    bool confirmOffsetIfNeeded(int ioa, bool fromCombo, const QString &kind) const;

    // ---- 人工确认工作流 ----
    /// 确认当前行（pass=true 已完成 / false 未完成），并写回 point_mapping
    void confirmRow(int sourceRow, bool pass);
    /// 清除当前行的人工确认（模型置空 + 映射状态回 UNTESTED）
    void clearManualResult(int sourceRow);
    /// 写回测试结果；有 mappingId 时精确更新当前 RCD 行，否则按类型/IOA 更新。
    void writeManualResultToDb(int ioa, const QString &status, const QString &recv,
                               int pointType, int mappingId = 0);
    /// 遥控/遥调二次认证：只校验当前登录用户，不允许在操作中切换身份。
    bool requireLoginReauth(const QString &operation, int ioa);

    Simu104View m_view;
    QWidget *m_window;
    Iec104Client *m_client = nullptr;
    std::array<Iec104Client *, 4> m_clients{};
    std::array<Iec104Client::ConnState, 4> m_channelStates{
        Iec104Client::Disconnected, Iec104Client::Disconnected,
        Iec104Client::Disconnected, Iec104Client::Disconnected};
    Simu104Model *m_model = nullptr;
    Simu104FilterProxy *m_proxy = nullptr;

    // 遥控/遥调"预置→执行"状态：-1 表示无待执行的预置（仅预置肯定确认后置位）
    int m_pendingYkIoa = -1;
    int m_pendingYtIoa = -1;
    float m_pendingYtValue = 0.0f;   // 遥调预置时实际发送的设定值（执行时复用，保证与预置一致）

    // 最近一次 UI 发起的命令上下文（用于确认回调匹配与预置门控）
    quint32 m_lastCmdIoa = 0;     // 0 表示无在途 UI 命令
    bool m_lastCmdIsYt = false;   // 是否遥调
    bool m_lastCmdIsPreset = false; // 是否预置/选择
    bool m_lastCmdIsCancel = false; // 是否为撤销命令

    // 遥控二次认证时间戳（60 秒内不重复询问）
    QDateTime m_lastReauthTime;

    // 总召期间仅显示开始/结束事件，避免逐点数据淹没通信事件列表。
    bool m_giInProgress = false;

    // 状态栏刷新定时器：在线时间 / 收发报文计数（1s）
    QTimer *m_statusTimer = nullptr;
};
