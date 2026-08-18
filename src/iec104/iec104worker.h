#pragma once

#include <QObject>
#include <QString>
#include <QByteArray>

#include "cs104_connection.h"
#include "iec60870_common.h"

class QTimer;

/// 104 连接工作线程封装。
///
/// 职责：在独立工作线程中驱动 lib60870-C 的 CS104_Connection（threadless 模式）。
/// 本类不依赖任何 Qt Widget；所有槽函数均在工作线程执行（由 Iec104Client 经
/// 队列调用进入），lib60870 回调（连接事件/ASDU/原始帧）通过 Qt 信号转发回 GUI 线程。
///
/// 线程模型：
///   - TCP 连接、STARTDT 握手、T1/T2/T3 超时、TESTFR 心跳、APCI 收发序号
///     全部由 lib60870 处理（见 CS104_Connection_run）；
///   - 本类只负责：创建/销毁连接、周期调用 run()、把回调翻译成 Qt 信号、
///     以及把业务侧构造好的 ASDU 字节发送出去（发送仍走库的发送队列/序号管理）。
class Iec104Worker : public QObject
{
    Q_OBJECT
public:
    explicit Iec104Worker(QObject *parent = nullptr);
    ~Iec104Worker() override;

    /// lib60870 CS104_ConnectionEvent 取值（与 cs104_connection.h 保持一致，
    /// 跨线程信号只需传递 int）
    enum WorkerEvent {
        EventOpened          = 0,  ///< TCP 已建立（尚未 STARTDT）
        EventClosed          = 1,  ///< 连接关闭/失败（含 T1/T3 超时断开）
        EventStartdtCon      = 2,  ///< 收到 STARTDT_CON，链路进入 ACTIVE
        EventStopdtCon       = 3,  ///< 收到 STOPDT_CON，链路进入 INACTIVE
        EventFailed          = 4   ///< 连接失败（预留，threadless 下不使用）
    };

public slots:
    /// 建立到主站的 TCP 连接并进入 threadless 轮询（阻塞连接，超时受 APCI T0 控制）
    void startConnection(const QString &host, int port, const QString &localIp = QString());
    /// 主动断开（客户端 disconnect/reconnect 时调用）
    void stopConnection();
    /// 发送一条完整 ASDU 字节（TI+VSQ+COT(2)+CA(2)+信息体），由库负责 APCI 封帧
    void sendAsdu(const QByteArray &asduBytes);
    /// 手动发送 TESTFR_ACT（U 帧）用于链路测试
    void sendTestFrame();
    /// 发送 STARTDT_ACT（用于链路复位后的重新激活）
    void sendStartDT();
    /// 发送 STOPDT_ACT（用于链路复位）
    void sendStopDT();
    /// 终止线程：停止轮询并释放连接资源（仅由析构前调用一次）
    void shutdown();

signals:
    /// shutdown() 已在工作线程完成连接与轮询资源释放。
    /// Iec104Client 用此信号触发 QThread 退出，避免清理任务与 quit() 竞态。
    void shutdownFinished();

    /// 连接事件（值为 WorkerEvent），在工作线程发出，接收方应作跨线程处理
    void connectionEvent(int event);
    /// startThreadless 连接失败（未建立 TCP 连接）
    void connectFailed();
    /// 收到一条 ASDU（重建为完整 ASDU 字节，含 6 字节头：TI+VSQ+COT(2)+CA(2)）
    void asduReceived(const QByteArray &asdu);
    /// 发出的原始 APDU 帧（含 0x68 起始符与长度字节）
    void frameSent(const QByteArray &raw);
    /// 收到的原始 APDU 帧（含 0x68 起始符与长度字节）
    void frameReceived(const QByteArray &raw);
    /// 收到 TESTFR_CON（测试帧确认）。库内部已清零心跳计数，此处仅向业务层转发，
    /// 用于在界面事件日志给出“测试帧有回复”的可见反馈（旧自研版有对应日志）。
    void testFrameConfirmed();
    /// 发送 ASDU 失败（库发送窗口已满或连接不可用，帧被丢弃）
    void sendFailed();

private:
    // lib60870 回调（C 函数指针，经 parameter 还原为 this，均在工作者线程调用）
    static void connectionHandler(void *parameter, CS104_Connection connection,
                                  CS104_ConnectionEvent event);
    static bool asduHandler(void *parameter, int address, CS101_ASDU asdu);
    static void rawMessageHandler(void *parameter, uint8_t *msg, int msgSize, bool sent);

    /// 清理并释放当前连接（抑制其 CLOSED 事件，避免误触发客户端重连逻辑）
    void destroyConnection();
    /// 启动周期轮询（run() 返回 false 即连接终止，自动停止）
    void startPollTimer();
    void stopPollTimer();

    CS104_Connection m_con = nullptr;   ///< 当前连接（仅在工作线程访问）
    QTimer *m_pollTimer = nullptr;      ///< 周期驱动 CS104_Connection_run 的定时器
    bool m_suppressClosed = false;      ///< 主动关闭时抑制一次 CLOSED 事件转发
};
