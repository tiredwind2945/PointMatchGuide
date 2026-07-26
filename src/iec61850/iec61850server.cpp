#include "iec61850server.h"
#include <QDebug>

// MMS PDU 类型常量
static const quint8 MMS_CONFIRMED_REQUEST  = 0xA0;
static const quint8 MMS_CONFIRMED_RESPONSE = 0xA1;
static const quint8 MMS_ERROR              = 0xA2;
static const quint8 MMS_REJECT             = 0xA3;
static const quint8 MMS_UNCONFIRMED       = 0xA0;

// MMS 服务 ID
static const quint8 MMS_ASSOCIATE           = 0x01;
static const quint8 MMS_READ               = 0x05;
static const quint8 MMS_WRITE              = 0x06;
static const quint8 MMS_GET_VARIABLE_ACCESS = 0x0A;

Iec61850Server::Iec61850Server(QObject *parent)
    : QObject(parent)
{
    m_server = new QTcpServer(this);
    connect(m_server, &QTcpServer::newConnection,
            this, &Iec61850Server::onNewConnection);
}

Iec61850Server::~Iec61850Server()
{
    stopServer();
}

void Iec61850Server::setPointModel(Simu61850Model *model)
{
    m_pointModel = model;
}

// ================= 启动/停止 =================
bool Iec61850Server::startServer(const QString &ip, int port)
{
    if (m_state == Running) return true;

    setState(Starting);
    emit eventOccurred(QString("启动 61850 Server %1:%2 ...").arg(ip).arg(port));

    // 先关闭旧连接
    if (m_server->isListening())
        m_server->close();

    QHostAddress addr(ip);
    if (!m_server->listen(addr, port)) {
        setState(Stopped);
        QString err = QString("61850 Server 启动失败: %1").arg(m_server->errorString());
        emit eventOccurred(err);
        emit errorOccurred(err);
        return false;
    }

    setState(Running);
    emit eventOccurred("61850 Server 已启动，等待 Client 连接...");
    return true;
}

void Iec61850Server::stopServer()
{
    if (m_state == Stopped) return;

    // 关闭所有客户端连接
    for (auto *client : qAsConst(m_clients)) {
        client->disconnectFromHost();
    }
    m_clients.clear();

    m_server->close();
    setState(Stopped);
    emit eventOccurred("61850 Server 已停止");
}

// ================= 连接处理 =================
void Iec61850Server::onNewConnection()
{
    while (m_server->hasPendingConnections()) {
        QTcpSocket *client = m_server->nextPendingConnection();
        m_clients.append(client);

        connect(client, &QTcpSocket::readyRead,
                this, &Iec61850Server::onClientReadyRead);
        connect(client, &QTcpSocket::disconnected,
                this, &Iec61850Server::onClientDisconnected);

        QString ip = client->peerAddress().toString();
        emit clientConnected(ip);
        emit eventOccurred(QString("Client 连接: %1").arg(ip));
        qDebug() << "61850 Client connected:" << ip;
    }
}

void Iec61850Server::onClientReadyRead()
{
    auto *client = qobject_cast<QTcpSocket *>(sender());
    if (!client) return;

    QByteArray data = client->readAll();
    if (data.isEmpty()) return;

    qDebug() << "61850 RX:" << data.size() << "bytes" << data.toHex().left(40);

    // 简化的 MMS PDU 解析
    // 实际 MMS 使用 OSI 协议栈（ACSE/Presentation/Session）
    // 这里做最简化的 TCP 层解析
    if (data.size() < 3) return;

    quint8 pduType = static_cast<quint8>(data.at(0));

    // 检查是否为 MMS confirmed-request PDU
    if (pduType == MMS_CONFIRMED_REQUEST) {
        // 简化解析：提取 invoke ID 和 service
        if (data.size() < 5) return;
        quint32 invokeId = static_cast<quint8>(data.at(2));
        quint8 serviceId = static_cast<quint8>(data.at(4));

        switch (serviceId) {
        case MMS_ASSOCIATE:
            handleMmsAssociate(client, data);
            break;
        case MMS_READ:
            handleMmsRead(client, data);
            break;
        case MMS_WRITE:
            handleMmsWrite(client, data);
            break;
        default:
            qDebug() << "61850 Unknown MMS service:" << serviceId;
            break;
        }
    }
    // 检查是否为 ISO 8073 Association Request（ACSE）
    else if (pduType == 0x61 || pduType == 0x62) {
        // ACSE Associate Request → 回复 Associate Response
        handleMmsAssociate(client, data);
    }
    // 其他（可能是心跳或测试）
    else {
        qDebug() << "61850 Unknown PDU type:" << QString::number(pduType, 16);
    }
}

void Iec61850Server::onClientDisconnected()
{
    auto *client = qobject_cast<QTcpSocket *>(sender());
    if (!client) return;

    QString ip = client->peerAddress().toString();
    m_clients.removeOne(client);
    client->deleteLater();

    emit clientDisconnected(ip);
    emit eventOccurred(QString("Client 断开: %1").arg(ip));
}

// ================= MMS 服务处理 =================
void Iec61850Server::handleMmsAssociate(QTcpSocket *client, const QByteArray &pdu)
{
    Q_UNUSED(pdu);
    // 发送简化版 Associate Response
    QByteArray resp;
    resp.append(char(0x62));  // ACSE Associate Response
    resp.append(char(0x04));
    resp.append(char(0x00));
    resp.append(char(0x00));
    client->write(resp);

    emit eventOccurred("MMS Association 建立");
}

void Iec61850Server::handleMmsRead(QTcpSocket *client, const QByteArray &pdu)
{
    Q_UNUSED(pdu);
    // 简化的 Read Response
    // 实际应根据请求的变量名返回对应数据
    QByteArray resp;
    resp.append(char(MMS_CONFIRMED_RESPONSE));
    resp.append(char(0x00));
    resp.append(char(0x01));  // invoke ID
    resp.append(char(MMS_READ));
    resp.append(char(0x00));  // success
    client->write(resp);
}

void Iec61850Server::handleMmsWrite(QTcpSocket *client, const QByteArray &pdu)
{
    Q_UNUSED(pdu);
    // 简化的 Write Response
    QByteArray resp;
    resp.append(char(MMS_CONFIRMED_RESPONSE));
    resp.append(char(0x00));
    resp.append(char(0x01));
    resp.append(char(MMS_WRITE));
    resp.append(char(0x00));  // success
    client->write(resp);
}

// ================= Report 发送 =================
void Iec61850Server::onDataChanged(const QString &ied, const QString &ref,
                                   const QVariant &value, quint8 quality)
{
    if (m_state != Running || m_clients.isEmpty()) return;

    sendReport(ied, ref, value, quality);
}

void Iec61850Server::sendReport(const QString &ied, const QString &ref,
                                const QVariant &value, quint8 quality)
{
    Q_UNUSED(quality);

    // 构造简化版 Report PDU
    // 实际 IEC 61850 Report 使用 MMS Unconfirmed PDU + Report 类型
    QByteArray report;

    // MMS Unconfirmed PDU
    report.append(char(MMS_UNCONFIRMED));
    report.append(char(0x80));  // unconfirmed-service
    report.append(char(0x00));  // length (placeholder)

    // Report-TypeID
    report.append(char(0x00));

    // IED 名称 (VisibleString)
    QByteArray iedBytes = ied.toUtf8();
    report.append(char(0x1A));  // MMS VisibleString
    report.append(static_cast<char>(iedBytes.size()));
    report.append(iedBytes);

    // Reference (VisibleString)
    QByteArray refBytes = ref.toUtf8();
    report.append(char(0x1A));
    report.append(static_cast<char>(refBytes.size()));
    report.append(refBytes);

    // 数据值
    if (value.type() == QVariant::Bool) {
        report.append(char(0x83));  // MMS Boolean
        report.append(char(0x01));
        report.append(value.toBool() ? char(0x01) : char(0x00));
    } else if (value.type() == QVariant::Double || value.type() == QVariant::Int) {
        report.append(char(0x84));  // MMS Integer
        report.append(char(0x04));
        qint32 intVal = static_cast<qint32>(value.toDouble());
        report.append(static_cast<char>((intVal >> 24) & 0xFF));
        report.append(static_cast<char>((intVal >> 16) & 0xFF));
        report.append(static_cast<char>((intVal >> 8) & 0xFF));
        report.append(static_cast<char>(intVal & 0xFF));
    }

    // 修正长度字段
    if (report.size() > 3) {
        report[2] = static_cast<char>(report.size() - 3);
    }

    // 发送给所有在线客户端
    QMutexLocker lock(&m_mutex);
    for (auto *client : qAsConst(m_clients)) {
        if (client->state() == QAbstractSocket::ConnectedState) {
            client->write(report);
        }
    }

    m_reportCount++;
    emit reportSent(ied, ref);
}

// ================= BER 编码辅助 =================
QByteArray Iec61850Server::berEncodeVisibleString(const QString &s)
{
    QByteArray bytes = s.toUtf8();
    QByteArray result;
    result.append(char(0x1A));
    result.append(static_cast<char>(bytes.size()));
    result.append(bytes);
    return result;
}

QByteArray Iec61850Server::berEncodeUnsigned(int val)
{
    QByteArray result;
    result.append(char(0x84));
    if (val <= 0xFF) {
        result.append(char(0x01));
        result.append(static_cast<char>(val));
    } else if (val <= 0xFFFF) {
        result.append(char(0x02));
        result.append(static_cast<char>((val >> 8) & 0xFF));
        result.append(static_cast<char>(val & 0xFF));
    } else {
        result.append(char(0x04));
        result.append(static_cast<char>((val >> 24) & 0xFF));
        result.append(static_cast<char>((val >> 16) & 0xFF));
        result.append(static_cast<char>((val >> 8) & 0xFF));
        result.append(static_cast<char>(val & 0xFF));
    }
    return result;
}

QByteArray Iec61850Server::berEncodeInteger(int val)
{
    QByteArray result;
    result.append(char(0x85));
    if (val >= -128 && val <= 127) {
        result.append(char(0x01));
        result.append(static_cast<char>(val));
    } else {
        result.append(char(0x02));
        result.append(static_cast<char>((val >> 8) & 0xFF));
        result.append(static_cast<char>(val & 0xFF));
    }
    return result;
}

// ================= 状态管理 =================
void Iec61850Server::setState(ServerState s)
{
    if (m_state == s) return;
    m_state = s;
    emit stateChanged(s);
}
