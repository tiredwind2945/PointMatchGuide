#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QByteArray>
#include <memory>

class QSerialPort;

// ====================================================================
// IEC103 串口通信层（通信管理层）
//
// 职责：串口管理、数据收发、通信状态维护。支持 RS232 / RS485 / 光电转换设备
//       （仅需配置串口参数即可，对协议层透明）。
// 事件驱动：串口数据到达 → dataReceived 信号；状态变化 → stateChanged。
// 本层不解析协议，仅提供字节流传输能力。
// ====================================================================

/// 串口通信配置
struct Iec103SerialConfig
{
    QString portName;        ///< 串口号（COM1 / /dev/ttyS0 / /dev/ttyUSB0）
    int baudRate = 9600;     ///< 波特率（2400/4800/9600/19200/38400/57600/115200）
    int dataBits = 8;        ///< 数据位（5/6/7/8）
    int parity = 0;          ///< 校验：0=无 1=偶 2=奇
    int stopBits = 1;        ///< 停止位（1/2）
    int flowControl = 0;     ///< 流控：0=无 1=硬件(RTS/CTS)
    int responseTimeoutMs = 1000;  ///< 命令应答超时（毫秒，主站状态机用）
};

/// 串口通信层封装
class Iec103Serial : public QObject
{
    Q_OBJECT
public:
    enum State { Disconnected, Connecting, Connected };
    Q_ENUM(State)

    explicit Iec103Serial(QObject *parent = nullptr);
    ~Iec103Serial() override;

    /// 设置串口参数（需在 open 前调用）
    void setConfig(const Iec103SerialConfig &cfg) { m_cfg = cfg; }
    Iec103SerialConfig config() const { return m_cfg; }

    /// 打开串口（按当前配置），失败返回 false 并发出 errorOccurred
    bool open();
    /// 关闭串口
    void close();

    bool isOpen() const;
    State state() const { return m_state; }

    /// 发送原始字节（未连接返回 false）
    bool send(const QByteArray &data);

    // ---- 统计 ----
    qint64 txBytes() const { return m_txBytes; }
    qint64 rxBytes() const { return m_rxBytes; }
    /// 通信空闲时间（毫秒，最后一次收发至今）
    qint64 idleMs() const;

    /// 枚举本机可用串口（友好名称 + 端口名）
    static QStringList availablePorts();

signals:
    /// 收到串口数据（原始字节流）
    void dataReceived(const QByteArray &data);
    /// 已发出的原始字节
    void dataSent(const QByteArray &data);
    /// 串口状态变化
    void stateChanged(Iec103Serial::State state);
    /// 错误（打开失败/读写错误）
    void errorOccurred(const QString &error);

private:
    void setState(State s);

    std::unique_ptr<QSerialPort> m_port;  ///< 串口对象（智能指针托管，符合项目禁止裸 new/delete 约定）
    Iec103SerialConfig m_cfg;
    State m_state = Disconnected;
    qint64 m_txBytes = 0;
    qint64 m_rxBytes = 0;
    qint64 m_lastActivityMs = 0;     ///< 最近一次收发的时间戳（QElapsedTimer 毫秒）
};
