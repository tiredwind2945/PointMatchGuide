#pragma once

#include <QObject>
#include <QThread>
#include <QTimer>
#include <QDateTime>
#include <QList>

#include "iec104defs.h"

class Iec104Worker;

/// IEC 60870-5-104 客户端（模拟调度主站）
///
/// 底层改用 lib60870 主站（threadless 模式 + 工作线程轮询）：TCP 连接、STARTDT 握手、
/// T1/T2/T3 超时、TESTFR 心跳、APCI 收发序号全部交给库处理。
/// 本类保留对外公共 Qt API 与遥控/遥调命令状态机，并负责 ASDU 字节的编解码
/// （命令帧 SCO/SEP 仍按国标 bit0 / 南网 bit7 手写，线上字节与自研实现一致）。
class Iec104Client : public QObject
{
    Q_OBJECT
public:
    enum ConnState { Disconnected, Connecting, Connected };
    Q_ENUM(ConnState)

    /// 遥控/遥调命令字（SCO/SEP）编码格式
    enum CommandFormat {
        CmdFormatStandard = 0,   // 国标 IEC 104：S/E 用 bit0（SCO 另含 DCS=bit4-5）
        CmdFormatNARI = 1        // 南网扩展（南瑞 PCS）：SCO bit0=SCS（0分/1合）、bit7=S/E；
                                 // SEP 同为国标 S/E 移至 bit7（预置=0x80/执行=0x00）
    };
    Q_ENUM(CommandFormat)

    explicit Iec104Client(QObject *parent = nullptr);
    ~Iec104Client() override;

    // 连接管理
    void connectTo(const QString &ip, int port);
    void disconnect();
    void reconnect();
    /// 设置连接源地址（本机 IP，留空表示由系统自动选路；多网卡/A网环境应显式配置）
    void setLocalAddress(const QString &ip) { m_localIp = ip; }
    QString localAddress() const { return m_localIp; }

    // 104 操作命令
    void sendGeneralInterrogation();
    void sendClockSync();
    void sendTestFrame();
    void sendLinkReset();

    // 遥信遥测手动发送（IOA 为 24 位；cot 默认 COT_SPONT，可指定 COT_INTROGEN 等）
    void sendYX(quint32 ioa, bool on, quint8 cot = COT_SPONT);
    void sendYC(quint32 ioa, float value, quint8 cot = COT_SPONT);

    // ---- 遥控/遥调命令（命令状态机：单飞 + 确认超时）----
    // 返回 false 表示未连接或命令通道繁忙（UI 单步命令拒绝排队，直接失败）
    // 遥控（close=true 表示控合，false 表示控分）
    bool sendRemoteSelect(quint32 ioa, bool close = false);    // 选择/预置（等待确认后置 pending）
    bool sendRemoteExecute(quint32 ioa, bool close = false);   // 执行
    /// 撤销（COT=8）；type 为命令 TI（C_SC_NA_1 遥控 / C_SE_NC_1 遥调）。
    /// 若存在同 IOA、同类型的在途命令，撤销会抢占该命令并等待撤销确认；
    /// 否则按普通命令发送（忙时拒绝）。
    bool sendRemoteCancel(quint32 ioa, quint8 type);           // 撤销（COT=8）
    // 遥调（短浮点设定命令，select=true 表示预置/选择，false 表示执行）
    bool sendSetpointCommand(quint32 ioa, float value, bool select);

    // 选择→执行 自动串联（对点引擎下行用；未连接返回 false；忙时自动排队）
    bool sendRemoteControl(quint32 ioa, bool close);
    bool sendSetpoint(quint32 ioa, float value);

    /// 设置公共地址（ASDU，两字节）。发送与接收校验均使用该值，默认 1
    void setAsduAddr(quint16 asdu) { m_asduAddr = asdu; }
    quint16 asduAddr() const { return m_asduAddr; }

    /// 设置 SCO/SEP 编码格式（连接建立前配置，默认国标标准）
    void setCommandFormat(CommandFormat f) { m_cmdFormat = f; }
    CommandFormat commandFormat() const { return m_cmdFormat; }

    /// 设置命令确认超时（毫秒，默认 5000），仅影响遥控/遥调状态机
    void setCommandTimeoutMs(int ms) {
        m_cmdTimeoutMs = qMax(200, ms);
        m_cmdTimer.setInterval(m_cmdTimeoutMs);
    }
    int commandTimeoutMs() const { return m_cmdTimeoutMs; }

    /// 是否有遥控/遥调命令在等待确认（含排队中的后续步骤）
    bool isCommandBusy() const { return m_cmdBusy; }

    // 状态查询
    ConnState state() const { return m_state; }
    bool isConnected() const { return m_state == Connected; }
    quint32 txCount() const { return m_txCount; }
    quint32 rxCount() const { return m_rxCount; }
    qint64 onlineSeconds() const;
    QString lastError() const { return m_lastError; }

    /// 判断是否为双方约定的“初始化完成”标志帧：
    /// C_IC_NA_1 + ACT_TERM + IOA=0 + QOI=20 + 当前公共地址。
    static bool isInitializationCompleteAsdu(const QByteArray &asdu,
                                             quint16 expectedAsduAddr);

signals:
    void stateChanged(Iec104Client::ConnState state);
    void errorOccurred(const QString &errorString);
    void frameSent(const QByteArray &raw);
    void frameReceived(const QByteArray &raw);

    // 遥信遥测接收（总召或自发；ts 为帧内 CP56Time2a 时标，无时标类型时无效）
    void yxDataReceived(quint32 ioa, bool value, quint8 quality,
                        const QDateTime &ts = {});

    void ycDataReceived(quint32 ioa, float value, quint8 quality,
                        const QDateTime &ts = {});
    // 总召流程
    void generalInterrogationStarted();
    void generalInterrogationComplete();
    /// 被动收到厂站服务端发送的初始化完成标志；客户端不会为此发送总召。
    void initializationComplete();

    /// 遥控/遥调命令完成（确认已收到或已超时）。
    /// type 为命令 TI（C_SC_NA_1/C_SE_NC_1）；ok=false 表示 COT 否定(P/N=1)或确认超时；
    /// desc 为原因描述；silent=true 表示自动化链路（对点引擎）发起的命令，调用方不应弹窗。
    void commandFinished(quint8 type, quint32 ioa, bool ok,
                         const QString &desc, bool silent = false);

    // 日志
    void eventOccurred(const QString &event);

private slots:
    // 工作线程回调桥接（经队列连接，均在 GUI 线程执行）
    void onWorkerConnectionEvent(int event);
    void onWorkerAsduReceived(const QByteArray &asdu);
    void onWorkerConnectFailed();
    void onFrameSent(const QByteArray &raw);
    void onFrameReceived(const QByteArray &raw);

    void onReconnectTimeout();
    void onGITimeout();
    void onCommandTimeout();

private:
    // 命令状态机单步
    struct CmdStep {
        quint8 type = 0;      // C_SC_NA_1 / C_SE_NC_1
        quint32 ioa = 0;      // 24 位信息体地址
        float value = 0.0f;   // 遥调设定值（C_SE_NC_1）
        bool close = false;   // 遥控控合/控分
        bool select = false;  // 选择/预置（S/E=1）
        bool deactivate = false; // 取消命令（COT=撤销）
        bool silent = false;  // 自动化链路发起，不提示 UI
    };

    // ASDU 处理（收到的 ASDU 由 worker 重建为完整字节：TI+VSQ+COT(2)+CA(2)+信息体）
    void handleIFrame(const QByteArray &asdu);

    // 命令状态机
    bool startCommand(const QList<CmdStep> &steps, bool rejectIfBusy);
    void processNextCommand();
    void sendCmdStep(const CmdStep &step);
    void completeCommand(bool ok, const QString &desc);
    quint8 buildSco(const CmdStep &step) const;
    quint8 buildSep(const CmdStep &step) const;

    // 把已构造好的完整 ASDU 字节投递给工作线程发送（由库负责 APCI 封帧）
    void sendAsdu(const QByteArray &asduBytes);

    void setState(ConnState s);
    void reset();

    QThread *m_thread = nullptr;         ///< 承载 lib60870 threadless 轮询的工作线程
    Iec104Worker *m_worker = nullptr;    ///< 工作线程封装（仅经队列连接访问）

    // 协议定时器（均在 GUI 线程）
    QTimer m_reconnectTimer;   // 异常断开后自动重连
    QTimer m_giTimer;          // 总召超时
    QTimer m_cmdTimer;         // 遥控/遥调命令确认超时

    // 状态
    ConnState m_state = Disconnected;
    bool m_userDisconnect = false;   // 用户主动断开（不触发自动重连）
    bool m_linkResetPending = false; // 链路复位流程：等 STOPDT_CON 后重新 STARTDT

    // 统计
    quint32 m_txCount = 0;
    quint32 m_rxCount = 0;
    QDateTime m_connectTime;

    // 连接参数
    QString m_remoteIp;
    int m_remotePort = 2404;
    QString m_localIp;             // 本机源地址（空=不绑定，系统选路）
    QString m_lastError;
    quint16 m_asduAddr = 1;        // 公共地址（ASDU），发送/接收校验共用

    // 命令状态机数据
    CommandFormat m_cmdFormat = CmdFormatStandard;  // SCO/SEP 编码格式
    int m_cmdTimeoutMs = 5000;                      // 命令确认超时（毫秒）
    bool m_cmdBusy = false;                         // 有命令正在等待确认
    QList<CmdStep> m_cmdQueue;                      // 排队中的命令步骤（对点引擎串联）
    CmdStep m_cmdCurrent;                           // 当前等待确认的命令

    // 最近完成/超时的命令（用于识别重复或迟到确认，避免误报“无待确认命令”）
    quint8 m_lastDoneType = 0;
    quint32 m_lastDoneIoa = 0;
    bool m_lastDoneOk = false;
    QDateTime m_lastDoneTime;
};
