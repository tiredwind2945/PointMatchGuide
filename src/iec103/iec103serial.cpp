#include "iec103serial.h"
#include "logging/logcategories.h"

#include <QSerialPort>
#include <QSerialPortInfo>
#include <QDebug>
#include <QElapsedTimer>

namespace {
/// 全局计时器，用于计算通信空闲时间
QElapsedTimer &elapsedClock()
{
    static QElapsedTimer clock;
    static bool started = false;
    if (!started) {
        clock.start();
        started = true;
    }
    return clock;
}

QSerialPort::Parity mapParity(int parity)
{
    switch (parity) {
    case 1: return QSerialPort::EvenParity;
    case 2: return QSerialPort::OddParity;
    default: return QSerialPort::NoParity;
    }
}

QSerialPort::StopBits mapStopBits(int stopBits)
{
    return (stopBits == 2) ? QSerialPort::TwoStop : QSerialPort::OneStop;
}

QSerialPort::DataBits mapDataBits(int dataBits)
{
    switch (dataBits) {
    case 5: return QSerialPort::Data5;
    case 6: return QSerialPort::Data6;
    case 7: return QSerialPort::Data7;
    default: return QSerialPort::Data8;
    }
}

QSerialPort::FlowControl mapFlowControl(int fc)
{
    return (fc == 1) ? QSerialPort::HardwareControl : QSerialPort::NoFlowControl;
}
} // namespace

Iec103Serial::Iec103Serial(QObject *parent)
    : QObject(parent)
{
    // 初始化最近活动时间，避免空闲统计在未收发前给出异常大值
    m_lastActivityMs = elapsedClock().elapsed();

    // 串口对象由智能指针托管（项目约定禁止裸 new/delete）；
    // 以 this 为父对象，便于 QSerialPort 信号关联与统一销毁
    m_port = std::make_unique<QSerialPort>(this);

    connect(m_port.get(), &QSerialPort::readyRead, this, [this]() {
        // 串口数据到达：一次性读取全部可用字节，转发给上层解析
        const QByteArray data = m_port->readAll();
        m_rxBytes += data.size();
        m_lastActivityMs = elapsedClock().elapsed();
        emit dataReceived(data);
    });

    connect(m_port.get(), &QSerialPort::errorOccurred, this, [this](QSerialPort::SerialPortError err) {
        if (err == QSerialPort::NoError)
            return;
        const QString msg = m_port->errorString();
        qCWarning(logComm) << "串口错误：" << msg;
        // 非正常关闭（如拔线）时重置状态，避免界面残留 Connected
        if (err == QSerialPort::ResourceError || err == QSerialPort::DeviceNotFoundError) {
            setState(Disconnected);
        }
        emit errorOccurred(msg);
    });
}

Iec103Serial::~Iec103Serial()
{
    if (isOpen())
        close();
}

bool Iec103Serial::open()
{
    if (m_cfg.portName.isEmpty()) {
        emit errorOccurred(QStringLiteral("未指定串口号"));
        return false;
    }
    if (isOpen())
        close();

    setState(Connecting);

    m_port->setPortName(m_cfg.portName);
    m_port->setBaudRate(m_cfg.baudRate);
    m_port->setDataBits(mapDataBits(m_cfg.dataBits));
    m_port->setParity(mapParity(m_cfg.parity));
    m_port->setStopBits(mapStopBits(m_cfg.stopBits));
    m_port->setFlowControl(mapFlowControl(m_cfg.flowControl));

    if (!m_port->open(QIODevice::ReadWrite)) {
        const QString msg = m_port->errorString();
        setState(Disconnected);
        emit errorOccurred(QStringLiteral("打开串口 %1 失败：%2").arg(m_cfg.portName, msg));
        return false;
    }

    qCInfo(logComm) << "串口已打开：" << m_cfg.portName
                    << "波特率=" << m_cfg.baudRate;
    setState(Connected);
    return true;
}

void Iec103Serial::close()
{
    if (m_port && m_port->isOpen()) {
        m_port->close();
        qCInfo(logComm) << "串口已关闭：" << m_cfg.portName;
    }
    setState(Disconnected);
}

bool Iec103Serial::isOpen() const
{
    return m_port && m_port->isOpen();
}

bool Iec103Serial::send(const QByteArray &data)
{
    if (!isOpen() || data.isEmpty())
        return false;

    const qint64 written = m_port->write(data);
    if (written < 0) {
        emit errorOccurred(m_port->errorString());
        return false;
    }
    // 立即尝试刷新写缓冲（串口规约逐帧应答，需尽快发到线上）
    m_port->flush();

    // 按实际写入字节数统计，避免部分写入时多计
    m_txBytes += qMax<qint64>(0, written);
    m_lastActivityMs = elapsedClock().elapsed();
    emit dataSent(data);
    return true;
}

qint64 Iec103Serial::idleMs() const
{
    return elapsedClock().elapsed() - m_lastActivityMs;
}

QStringList Iec103Serial::availablePorts()
{
    QStringList names;
    const auto ports = QSerialPortInfo::availablePorts();
    for (const QSerialPortInfo &info : ports) {
        QString desc = info.description();
        if (desc.isEmpty())
            desc = info.portName();
        names << (desc + QStringLiteral(" [") + info.portName() + QStringLiteral("]"));
    }
    return names;
}

void Iec103Serial::setState(State s)
{
    if (m_state == s)
        return;
    m_state = s;
    emit stateChanged(s);
}
