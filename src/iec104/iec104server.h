#pragma once

#include <QObject>
#include <QThread>
#include <QDateTime>

class Iec104ServerWorker;

/// IEC 60870-5-104 服务端（模拟远动装置/子站）
///
/// 底层使用 lib60870 从站（threadless 模式 + 工作线程轮询）：TCP 监听、STARTDT 握手、
/// T1/T2/T3 超时、TESTFR 心跳、APCI 收发序号全部交给库处理。
/// 本类保留对外公共 Qt API（启动/停止/点值/统计），ASDU 字节编解码与总召应答、
/// 遥控/遥调确认逻辑在 worker 中实现；点值即总召应答数据源。
class Iec104Server : public QObject
{
    Q_OBJECT
public:
    explicit Iec104Server(QObject *parent = nullptr);
    ~Iec104Server() override;

    /// 启动服务端（ip 为空或 "0.0.0.0" 表示监听所有网卡）
    void start(const QString &ip, int port, quint16 asduAddr = 1);
    /// 停止服务端
    void stop();

    bool isRunning() const { return m_running; }
    int clientCount() const { return m_clientCount; }
    quint32 txCount() const { return m_txCount; }
    quint32 rxCount() const { return m_rxCount; }
    qint64 onlineSeconds() const;

    /// 设置/更新点值；spontaneous=true 时立即自发上送（总召应答始终使用当前点值）
    void setPointValue(int ioa, int type, bool yxOn, float ycValue,
                       quint8 quality = 0, bool spontaneous = false);
    /// 删除点（不再参与总召应答与自发上送）
    void removePoint(int ioa);

signals:
    void stateChanged(bool running);
    void clientConnected(const QString &ip);
    void clientDisconnected(const QString &ip);
    void eventOccurred(const QString &event);
    /// 收到遥控/遥调命令（type=C_SC_NA_1/C_SE_NC_1；desc 含选择/执行/值等）
    void commandReceived(quint8 type, quint32 ioa, const QString &desc);
    /// 点值发生变化（收到主站上送 / 遥控/遥调执行联动后）
    void pointUpdated(int ioa, int type, bool yxOn, float ycValue, quint8 quality);
    void frameSent(const QByteArray &raw);
    void frameReceived(const QByteArray &raw);

private slots:
    void onServerStarted();
    void onServerStartFailed(const QString &reason);
    void onServerStopped();
    void onClientConnected(const QString &ip);
    void onClientDisconnected(const QString &ip);
    void onFrameSent(const QByteArray &raw);
    void onFrameReceived(const QByteArray &raw);

private:
    void setRunning(bool running);

    QThread *m_thread = nullptr;          ///< 承载 lib60870 threadless 轮询的工作线程
    Iec104ServerWorker *m_worker = nullptr;

    bool m_running = false;
    int m_clientCount = 0;
    quint32 m_txCount = 0;
    quint32 m_rxCount = 0;
    QDateTime m_startTime;
};
