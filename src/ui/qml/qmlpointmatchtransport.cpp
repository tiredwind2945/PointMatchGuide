#include "qmlpointmatchtransport.h"
#include "networkpagestate.h"
#include "projectdata/pointtypes.h"
#include <cmath>

QmlPointMatchTransport::QmlPointMatchTransport(NetworkPageState *network, QObject *parent)
    : PointMatchTransport(parent), m_network(network)
{
    connect(network, &NetworkPageState::currentYx, this, &PointMatchTransport::yxReceived);
    connect(network, &NetworkPageState::currentYc, this, &PointMatchTransport::ycReceived);
    connect(network, &NetworkPageState::changed, this, &PointMatchTransport::channelStateChanged);
    connect(network, &NetworkPageState::serverAvailable, this, &QmlPointMatchTransport::bindServer);
    bindServer();
}
void QmlPointMatchTransport::bindServer()
{
    auto *s = m_network->server(); if (!s) return;
    connect(s, &PowerComm::Iec61850::Iec61850Server::associationConnected, this, [this](const PowerComm::Iec61850::AssociationInfo &a) {
        m_sessions.insert(a.associationId, a); emit channelStateChanged();
    });
    connect(s, &PowerComm::Iec61850::Iec61850Server::associationDisconnected, this, [this](const PowerComm::Iec61850::AssociationInfo &a) {
        m_sessions.remove(a.associationId); emit channelStateChanged();
    });
    connect(s, &PowerComm::Iec61850::Iec61850Server::stateChanged, this, [this] {
        if (!is61850ServerRunning()) m_sessions.clear();
        emit channelStateChanged();
    });
    connect(s, &PowerComm::Iec61850::Iec61850Server::writeRequested, this, &QmlPointMatchTransport::onMmsWrite);
}
void QmlPointMatchTransport::setPoints(const QVector<PointMappingRecord> &points)
{
    m_points.clear();
    QVector<Simu61850Point> references;
    for (const auto &p : points) if (p.scdPointId > 0 && !m_points.contains(p.scdReference)) {
        m_points.insert(p.scdReference, p);
        Simu61850Point point; point.reference=p.scdReference; point.iedName=p.iedName; point.pointType=p.scdPointType;
        references.append(point);
    }
    m_references.loadPoints(references);
}
bool QmlPointMatchTransport::is104Connected() const { auto *c = m_network->currentClient(); return c && c->isConnected(); }
int QmlPointMatchTransport::commonAddress() const { return m_network->fields().value("asdu").toInt(); }
bool QmlPointMatchTransport::is61850ServerRunning() const { auto *s = m_network->server(); return s && s->isRunning(); }
int QmlPointMatchTransport::clientCount() const { return m_sessions.size(); }
bool QmlPointMatchTransport::hasRequiredReportReceivers() const { return is61850ServerRunning() && !m_sessions.isEmpty(); }
bool QmlPointMatchTransport::is61850PointChannelReady(const QString &ref, int) const
{
    if (!hasRequiredReportReceivers() || !m_points.contains(ref)) return false;
    for (const auto &a : m_sessions) if (a.iedName == m_points.value(ref).iedName) return true;
    return false;
}
bool QmlPointMatchTransport::is61850PointReady(const QString &ref, int type) const
{
    return is61850PointChannelReady(ref, type) && m_points.value(ref).scdPointType == type && m_network->server()->hasDataReference(ref);
}
bool QmlPointMatchTransport::readYXValue(const QString &ref, bool &value) const
{
    QVariant raw;
    if (!is61850PointReady(ref, PointType::YX) || !m_network->server()->readData(ref, &raw)) return false;
    value = raw.toBool(); return true;
}
bool QmlPointMatchTransport::simulateYX(const QString &ref, bool value, quint8 q, const QDateTime &ts)
{ return is61850PointReady(ref, PointType::YX) && m_network->server()->updateData(m_points.value(ref).iedName, ref, value, q, ts); }
bool QmlPointMatchTransport::simulateYC(const QString &ref, double value, quint8 q, const QDateTime &ts)
{ return std::isfinite(value) && is61850PointReady(ref, PointType::YC) && m_network->server()->updateData(m_points.value(ref).iedName, ref, value, q, ts); }
bool QmlPointMatchTransport::sendRemoteControl(int ioa, bool value)
{ return is104Connected() && m_network->currentClient()->sendRemoteControl(quint32(ioa), value); }
bool QmlPointMatchTransport::sendSetpoint(int ioa, double value)
{ return std::isfinite(value) && is104Connected() && m_network->currentClient()->sendSetpoint(quint32(ioa), float(value)); }

void QmlPointMatchTransport::onMmsWrite(const QString &reference, const QVariant &value)
{
    const int row=m_references.findRowByP6Ref(reference);
    emit mmsWriteReceived(row<0 ? reference : m_references.pointAt(row).reference,value);
}
