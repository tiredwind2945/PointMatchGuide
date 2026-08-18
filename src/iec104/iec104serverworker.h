#pragma once

#include <QObject>
#include <QString>
#include <QByteArray>
#include <QHash>

#include "cs104_slave.h"

class QTimer;

/// 104 服务端工作线程封装（模拟远动装置/子站，IEC60870-5-104 Server）。
///
/// 职责：在独立工作线程中驱动 lib60870-C 的 CS104_Slave（threadless 模式）。
/// 本类不依赖任何 Qt Widget；所有槽函数均在工作线程执行（由 Iec104Server 经
/// 队列调用进入），lib60870 回调（连接事件/总召/命令/原始帧）通过 Qt 信号转发回 GUI 线程。
///
/// 线程模型：
///   - TCP 监听、STARTDT/STOPDT 握手、TESTFR 心跳、APCI 收发序号全部由库处理；
///   - 本类负责创建/销毁 CS104_Slave、周期调用 tick()、把回调翻译成 Qt 信号、
///     以及按业务侧字节构造发送遥信/遥测 ASDU（总召应答与自发上送）。
class Iec104ServerWorker : public QObject
{
    Q_OBJECT
public:
    /// 服务端点值（总召应答数据源；品质字节为 104 QDS，bit7=IV=0x80 表示 BAD）
    struct ServerPoint {
        int type = 0;            ///< PointType::YX / PointType::YC
        bool yxOn = false;       ///< 遥信值（true=合）
        float ycValue = 0.0f;    ///< 遥测值
        quint8 quality = 0;      ///< 品质字节（104 QDS：bit7=IV=0x80 表示 BAD）
    };

    explicit Iec104ServerWorker(QObject *parent = nullptr);
    ~Iec104ServerWorker() override;

public slots:
    /// 启动 104 服务端（阻塞监听，绑定失败时发出 serverStartFailed）
    void startServer(const QString &ip, int port, quint16 asduAddr);
    /// 停止服务端（关闭监听并断开所有客户端）
    void stopServer();
    /// 终止线程：停止轮询并释放服务端资源（仅由析构前调用一次）
    void shutdown();
    /// 设置/更新点值；spontaneous=true 时立即自发上送（总召应答始终使用当前点值）
    void setPointValue(int ioa, int type, bool yxOn, float ycValue,
                       quint8 quality, bool spontaneous);
    /// 删除点（不再参与总召应答与自发上送）
    void removePoint(int ioa);

signals:
    /// shutdown() 已在工作线程完成服务端与轮询资源释放。
    void shutdownFinished();
    void serverStarted();
    void serverStartFailed(const QString &reason);
    void serverStopped();
    void clientConnected(const QString &ip);
    void clientDisconnected(const QString &ip);
    void eventOccurred(const QString &event);
    /// 收到遥控/遥调命令（type=C_SC_NA_1/C_SE_NC_1；desc 含选择/执行/值等）
    void commandReceived(quint8 type, quint32 ioa, const QString &desc);
    /// 点值发生变化（收到主站上送 / 遥控/遥调执行联动后），供界面刷新
    void pointUpdated(int ioa, int type, bool yxOn, float ycValue, quint8 quality);
    void frameSent(const QByteArray &raw);
    void frameReceived(const QByteArray &raw);

private:
    struct PendingCommand {
        quint8 type = 0;
        quint32 ioa = 0;
        bool close = false;
        float value = 0.0f;
        qint64 selectedAtMs = 0;
    };

    // lib60870 回调（C 函数指针，经 parameter 还原为 this，均在工作者线程调用）
    static bool connectionRequestHandler(void *parameter, const char *ipAddress);
    static void connectionEventHandler(void *parameter, IMasterConnection connection,
                                       CS104_PeerConnectionEvent event);
    static bool interrogationHandler(void *parameter, IMasterConnection connection,
                                     CS101_ASDU asdu, uint8_t qoi);
    static bool clockSyncHandler(void *parameter, IMasterConnection connection,
                                 CS101_ASDU asdu, CP56Time2a newTime);
    static bool asduHandler(void *parameter, IMasterConnection connection, CS101_ASDU asdu);
    static void rawMessageHandler(void *parameter, IMasterConnection connection,
                                  uint8_t *msg, int msgSize, bool sent);

    // 内部实现
    void handleInterrogation(IMasterConnection connection, CS101_ASDU asdu, uint8_t qoi);
    void handleCommand(IMasterConnection connection, CS101_ASDU asdu);
    /// 处理主站上送的遥信/遥测 ASDU：更新点值并转发界面
    /// 支持 TI=1/2/3/4/9/10/11/12/13/30/31/34/35/36
    void handleDataAsdu(IMasterConnection connection, CS101_ASDU asdu);
    /// 构造一条遥信/遥测 ASDU 字节（与 Iec104Client 发送侧一致的现场线规）
    QByteArray buildPointAsdu(int ioa, const ServerPoint &pt, quint8 cot, quint16 ca) const;
    void sendAsduTo(IMasterConnection connection, const QByteArray &asduBytes);
    void startPollTimer();
    void stopPollTimer();

    CS104_Slave m_slave = nullptr;          ///< 当前服务端（仅在工作线程访问）
    QTimer *m_pollTimer = nullptr;          ///< 周期驱动 CS104_Slave_tick 的定时器
    quint16 m_asduAddr = 1;                 ///< 公共地址（ASDU），发送与接收校验共用
    QHash<int, ServerPoint> m_points;       ///< IOA → 点值（总召应答数据源，工作线程独占）
    /// 每条主站连接各自的待执行预置，防止无预置执行或跨连接复用预置。
    QHash<quintptr, PendingCommand> m_pendingCommands;
};
