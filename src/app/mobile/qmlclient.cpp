#include "qmlclient.h"
#include "iec104client.h"

// ============================================================
// PointListModel
// ============================================================

PointListModel::PointListModel(QObject *parent)
    : QAbstractListModel(parent)
{
}

int PointListModel::rowCount(const QModelIndex &parent) const
{
    Q_UNUSED(parent)
    return m_points.size();
}

QVariant PointListModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_points.size())
        return {};

    const auto &p = m_points.at(index.row());
    switch (role) {
    case IoaRole:       return p.ioa;
    case TypeRole:      return p.type;
    case ValueRole:     return p.value;
    case QualityRole:   return p.quality;
    case TimestampRole: return p.timestamp;
    default:            return {};
    }
}

QHash<int, QByteArray> PointListModel::roleNames() const
{
    return {
        { IoaRole,       "ioa" },
        { TypeRole,      "type" },
        { ValueRole,     "value" },
        { QualityRole,   "quality" },
        { TimestampRole, "timestamp" }
    };
}

void PointListModel::upsertPoint(quint32 ioa, const QString &type,
                                  const QVariant &value, quint8 quality,
                                  const QDateTime &ts)
{
    for (int i = 0; i < m_points.size(); ++i) {
        if (m_points[i].ioa == ioa && m_points[i].type == type) {
            m_points[i].value = value;
            m_points[i].quality = quality;
            if (ts.isValid())
                m_points[i].timestamp = ts;
            QModelIndex idx = index(i);
            emit dataChanged(idx, idx, { ValueRole, QualityRole, TimestampRole });
            return;
        }
    }
    // 新点，追加
    beginInsertRows(QModelIndex(), m_points.size(), m_points.size());
    m_points.append({ ioa, type, value, quality, ts });
    endInsertRows();
    emit countChanged();
}

void PointListModel::clear()
{
    if (m_points.isEmpty())
        return;
    beginResetModel();
    m_points.clear();
    endResetModel();
    emit countChanged();
}

// ============================================================
// QmlIec104Client
// ============================================================

QmlIec104Client::QmlIec104Client(QObject *parent)
    : QObject(parent)
    , m_client(new Iec104Client(this))
{
    connect(m_client, &Iec104Client::stateChanged, this, [this](Iec104Client::ConnState) {
        emit stateChanged();
        emit statsChanged();
    });
    connect(m_client, &Iec104Client::errorOccurred, this, &QmlIec104Client::onEventOccurred);
    connect(m_client, &Iec104Client::eventOccurred, this, &QmlIec104Client::onEventOccurred);

    connect(m_client, &Iec104Client::yxDataReceived,
            this, &QmlIec104Client::onYxDataReceived);
    connect(m_client, &Iec104Client::ycDataReceived,
            this, &QmlIec104Client::onYcDataReceived);
    connect(m_client, &Iec104Client::commandFinished,
            this, &QmlIec104Client::onCommandFinished);
    connect(m_client, &Iec104Client::generalInterrogationStarted, this, [this]() {
        emit eventOccurred(QStringLiteral("总召已发送"));
    });
    connect(m_client, &Iec104Client::generalInterrogationComplete, this, [this]() {
        emit eventOccurred(QStringLiteral("总召完成"));
    });
}

// ---- Property getters ----

quint16 QmlIec104Client::asduAddr() const { return m_client->asduAddr(); }
int QmlIec104Client::state() const { return static_cast<int>(m_client->state()); }
bool QmlIec104Client::isConnected() const { return m_client->isConnected(); }

QString QmlIec104Client::stateText() const
{
    switch (m_client->state()) {
    case Iec104Client::Disconnected: return QStringLiteral("已断开");
    case Iec104Client::Connecting:   return QStringLiteral("连接中...");
    case Iec104Client::Connected:    return QStringLiteral("已连接");
    }
    return {};
}

quint32 QmlIec104Client::txCount() const { return m_client->txCount(); }
quint32 QmlIec104Client::rxCount() const { return m_client->rxCount(); }
qint64 QmlIec104Client::onlineSeconds() const { return m_client->onlineSeconds(); }
bool QmlIec104Client::isCommandBusy() const { return m_client->isCommandBusy(); }
QString QmlIec104Client::lastError() const { return m_client->lastError(); }

// ---- Property setters ----

void QmlIec104Client::setRemoteIp(const QString &ip)
{
    if (m_remoteIp == ip) return;
    m_remoteIp = ip;
    emit remoteIpChanged();
}

void QmlIec104Client::setRemotePort(int port)
{
    if (m_remotePort == port) return;
    m_remotePort = port;
    emit remotePortChanged();
}

void QmlIec104Client::setAsduAddr(quint16 asdu)
{
    if (m_client->asduAddr() == asdu) return;
    m_client->setAsduAddr(asdu);
    emit asduAddrChanged();
}

void QmlIec104Client::setCommandFormat(int format)
{
    if (m_cmdFormat == format) return;
    m_cmdFormat = format;
    m_client->setCommandFormat(
        format == 0 ? Iec104Client::CmdFormatStandard : Iec104Client::CmdFormatNARI);
    emit commandFormatChanged();
}

// ---- QML 操作 ----

void QmlIec104Client::connectTo()
{
    m_client->connectTo(m_remoteIp, m_remotePort);
}

void QmlIec104Client::disconnect()
{
    m_client->disconnect();
}

void QmlIec104Client::sendGeneralInterrogation()
{
    m_client->sendGeneralInterrogation();
}

void QmlIec104Client::sendClockSync()
{
    m_client->sendClockSync();
}

void QmlIec104Client::sendTestFrame()
{
    m_client->sendTestFrame();
}

void QmlIec104Client::sendRemoteControl(quint32 ioa, bool close)
{
    m_client->sendRemoteControl(ioa, close);
}

void QmlIec104Client::sendSetpoint(quint32 ioa, float value)
{
    m_client->sendSetpoint(ioa, value);
}

// ---- 内部槽 ----

void QmlIec104Client::onYxDataReceived(quint32 ioa, bool value, quint8 quality, const QDateTime &ts)
{
    m_yxModel.upsertPoint(ioa, QStringLiteral("YX"), value, quality, ts);
}

void QmlIec104Client::onYcDataReceived(quint32 ioa, float value, quint8 quality, const QDateTime &ts)
{
    m_ycModel.upsertPoint(ioa, QStringLiteral("YC"), value, quality, ts);
}

void QmlIec104Client::onCommandFinished(quint8 type, quint32 ioa, bool ok, const QString &desc, bool silent)
{
    if (!silent)
        emit commandResult(type, ioa, ok, desc);
}

void QmlIec104Client::onEventOccurred(const QString &event)
{
    emit eventOccurred(event);
}
