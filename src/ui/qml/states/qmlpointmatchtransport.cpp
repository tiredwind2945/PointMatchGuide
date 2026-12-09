#include "qmlpointmatchtransport.h"
#include "networkpagestate.h"
#include "projectdata/pointtypes.h"
#include "pointmatch/common/core/projectmode.h"
#include <cmath>
#include "projectdata/matching/gatewaynetworkpolicy.h"

namespace {
QString gatewayValueKey(const GatewayNetworkTarget &target)
{
    return target.iedName + QLatin1Char('/') + target.networkLeg;
}
}

QmlPointMatchTransport::QmlPointMatchTransport(NetworkPageState *network, QObject *parent)
    : PointMatchTransport(parent), m_network(network)
{
    connect(network, &NetworkPageState::currentInitializationComplete, this, &PointMatchTransport::initializationComplete);
    connect(network, &NetworkPageState::channelSampleWithReceipt, this,
        [this](int channel, const PowerComm::Iec104::PointSample &sample, const QDateTime &receivedAt) {
            // 主厂站的 104 输入是下发值，不能当作远动返回 SOE。
            if (m_network->projectMode() == QLatin1String(ProjectMode::kMasterStationPointMatch)) return;
            const bool single = sample.typeId == 1 || sample.typeId == 2 || sample.typeId == 30;
            const bool dual = sample.typeId == 3 || sample.typeId == 4 || sample.typeId == 31;
            if (!single && !dual) return;
            PointMatchSoeSample event;
            event.channel = channel; event.ioa = sample.ioa;
            event.value = single ? sample.singlePoint : sample.doublePoint == 2;
            event.quality = sample.quality;
            if (!sample.qualityPresent || sample.test || sample.negative
                || (dual && sample.doublePoint != 1 && sample.doublePoint != 2)) event.quality |= 0x80;
            event.typeId = sample.typeId; event.cause = sample.causeOfTransmission;
            const auto &timestamp = sample.timestamp;
            event.hasFullTimestamp = timestamp.kind == PowerComm::Iec104::TimestampKind::Cp56Time2a
                && !timestamp.invalid && timestamp.date.isValid() && timestamp.time.isValid();
            if (event.hasFullTimestamp) event.sourceTime = QDateTime(timestamp.date, timestamp.time);
            event.receivedTime = receivedAt;
            emit soeSampleReceived(event);
        });
    connect(network, &NetworkPageState::currentYx, this,
        [this](quint32 ioa, bool value, quint8 quality, const QDateTime &timestamp) {
            if (m_network->projectMode() != QLatin1String(ProjectMode::kMasterStationPointMatch))
                emit yxReceived(ioa, value, quality, timestamp);
        });
    connect(network, &NetworkPageState::currentYc, this,
        [this](quint32 ioa, float value, quint8 quality, const QDateTime &timestamp) {
            if (m_network->projectMode() != QLatin1String(ProjectMode::kMasterStationPointMatch))
                emit ycReceived(ioa, value, quality, timestamp);
        });
    connect(network, &NetworkPageState::currentSampleWithReceipt, this,
        [this](const PowerComm::Iec104::PointSample &sample, const QDateTime &receivedAt) {
            if (m_network->projectMode() != QLatin1String(ProjectMode::kMasterStationPointMatch)
                || sample.test || sample.negative)
                return;
            const bool single = sample.typeId == 1 || sample.typeId == 2 || sample.typeId == 30;
            const bool dual = sample.typeId == 3 || sample.typeId == 4 || sample.typeId == 31;
            const bool measured = sample.typeId == 9 || sample.typeId == 10 || sample.typeId == 11
                || sample.typeId == 12 || sample.typeId == 13 || sample.typeId == 14
                || sample.typeId == 21 || sample.typeId == 34 || sample.typeId == 35 || sample.typeId == 36;
            if (!single && !dual && !measured)
                return;
            QDateTime sourceTimestamp;
            const auto &timestamp = sample.timestamp;
            // CP24 has no date or hour; its legacy placeholder is not a source timestamp.
            if (timestamp.kind == PowerComm::Iec104::TimestampKind::Cp56Time2a
                && !timestamp.invalid && timestamp.date.isValid() && timestamp.time.isValid())
                sourceTimestamp = QDateTime(timestamp.date, timestamp.time);
            quint8 quality = sample.quality;
            if ((!sample.qualityPresent && sample.typeId != 21)
                || (dual && sample.doublePoint != 1 && sample.doublePoint != 2))
                quality |= 0x80;
            if (measured)
                emit masterStationYcReceived(sample.ioa, static_cast<float>(sample.measurement),
                    quality, sourceTimestamp, receivedAt);
            else
                emit masterStationYxReceived(sample.ioa,
                    single ? sample.singlePoint : sample.doublePoint == 2,
                    quality, sourceTimestamp, receivedAt);
        });
    connect(network, &NetworkPageState::changed, this, &PointMatchTransport::channelStateChanged);
    connect(network, &NetworkPageState::serverAvailable, this, &QmlPointMatchTransport::bindServer);
    connect(network, &NetworkPageState::channelYx, this, &PointMatchTransport::channelYxReceived);
    connect(network, &NetworkPageState::channelYc, this, &PointMatchTransport::channelYcReceived);
    connect(network,&NetworkPageState::channelSample,this,[this](int channel,const PowerComm::Iec104::PointSample &sample) {
        if(!m_interrogations.contains(channel) || sample.causeOfTransmission!=20)return;
        const bool single=sample.typeId==1 || sample.typeId==2 || sample.typeId==30;
        const bool dual=sample.typeId==3 || sample.typeId==4 || sample.typeId==31;
        const bool measured=sample.typeId==9 || sample.typeId==10 || sample.typeId==11 || sample.typeId==12
            || sample.typeId==13 || sample.typeId==14 || sample.typeId==21 || sample.typeId==34 || sample.typeId==35 || sample.typeId==36;
        if(!single && !dual && !measured)return;
        quint8 quality=sample.quality;
        if(sample.test || sample.negative || sample.timestamp.invalid || (!sample.qualityPresent && sample.typeId!=21)
            || (dual && sample.doublePoint!=1 && sample.doublePoint!=2))quality|=0x80;
        const QDateTime time(sample.timestamp.date,sample.timestamp.time);
        if(measured) {
            if(!std::isfinite(sample.measurement))quality|=0x80;
            emit interrogationYcReceived(channel,m_interrogations.value(channel),sample.ioa,sample.measurement,quality,time);
            return;
        }
        emit interrogationYxReceived(channel,m_interrogations.value(channel),sample.ioa,
            single?sample.singlePoint:sample.doublePoint==2,quality,time);
    });
    connect(network,&NetworkPageState::channelInterrogationFinished,this,[this](int channel,quint64 id,bool success,const QString &reason) {
        if(m_interrogations.value(channel)!=id || !id)return;
        m_interrogations.remove(channel);emit interrogationFinished(channel,id,success,reason);
    });
    bindServer();
}
void QmlPointMatchTransport::bindServer()
{
    auto *s = m_network->server(); if (!s) return;
    using Server = PowerComm::Iec61850::Iec61850Server;
    connect(s, &Server::dataUpdateDelayed, this, [this](quint64 id) { if(m_pending.contains(id)) emit updateDelayed(id); });
    connect(s, &Server::dataUpdateFinished, this, [this](quint64 id, Server::DataUpdateResult result) {
        if(!m_pending.contains(id)) return;
        const auto update=m_pending.take(id);const auto ref=update.first;
        UpdateResult outcome=UpdateResult::Rejected;
        switch(result) {
        case Server::DataUpdateResult::Updated:outcome=UpdateResult::Updated;break;
        case Server::DataUpdateResult::Cancelled:outcome=UpdateResult::Cancelled;break;
        case Server::DataUpdateResult::TimedOut:outcome=UpdateResult::TimedOut;break;
        case Server::DataUpdateResult::Rejected:break;
        }
        // Network pseudo-points mirror only confirmed updates.
        const auto gate = gatewayNetworkTarget(ref);
        if(outcome==UpdateResult::Updated && gate.isValid())
            m_gatewayValues[gatewayValueKey(gate)]=update.second.toBool();
        emit updateFinished(id,outcome);
    });
    connect(s, &PowerComm::Iec61850::Iec61850Server::associationConnected, this, [this](const PowerComm::Iec61850::AssociationInfo &a) {
        if (m_network->projectMode() == QLatin1String(ProjectMode::kMasterStationPointMatch))
            return;
        m_sessions.insert(a.associationId, a); emit channelStateChanged();
    });
    connect(s, &PowerComm::Iec61850::Iec61850Server::associationDisconnected, this, [this](const PowerComm::Iec61850::AssociationInfo &a) {
        if (m_network->projectMode() == QLatin1String(ProjectMode::kMasterStationPointMatch))
            return;
        if (!m_sessions.contains(a.associationId)) return;
        const auto existing = m_sessions.value(a.associationId);
        if ((!a.remoteIp.isEmpty() && a.remoteIp != existing.remoteIp)
            || (!a.localIp.isEmpty() && a.localIp != existing.localIp)
            || (!a.iedName.isEmpty() && a.iedName != existing.iedName)
            || (!a.networkLeg.isEmpty() && a.networkLeg != existing.networkLeg)
            || (!a.accessPoint.isEmpty() && a.accessPoint != existing.accessPoint)) return;
        m_sessions.remove(a.associationId); emit channelStateChanged();
    });
    connect(s, &PowerComm::Iec61850::Iec61850Server::stateChanged, this, [this] {
        if (!is61850ServerRunning()) { m_sessions.clear(); m_gatewayValues.clear(); }
        emit channelStateChanged();
    });
    connect(s, &PowerComm::Iec61850::Iec61850Server::writeRequested, this, &QmlPointMatchTransport::onMmsWrite);
}
const QHash<quint64, PowerComm::Iec61850::AssociationInfo> &QmlPointMatchTransport::reportSessions() const
{
    return m_network->projectMode() == QLatin1String(ProjectMode::kMasterStationPointMatch)
        ? m_network->masterReceiverSessions() : m_sessions;
}
void QmlPointMatchTransport::setPoints(const QVector<PointMappingRecord> &points)
{
    m_points.clear();
    QVector<MmsPointReference> references;
    for (const auto &p : points) if (p.scdPointId > 0 && !m_points.contains(p.scdReference)) {
        m_points.insert(p.scdReference, p);
        references.append({p.iedName, p.scdReference});
    }
    m_references.loadPoints(references);
}
bool QmlPointMatchTransport::is104Connected() const { auto *c = m_network->currentClient(); return c && c->isConnected(); }
int QmlPointMatchTransport::commonAddress() const { return m_network->fields().value("asdu").toInt(); }
bool QmlPointMatchTransport::is61850ServerRunning() const { auto *s = m_network->server(); return s && s->isRunning(); }
QString QmlPointMatchTransport::masterReceiverIssue() const { return m_network->masterReceiverIssue(); }
int QmlPointMatchTransport::clientCount() const { return reportSessions().size(); }
bool QmlPointMatchTransport::hasRequiredReportReceivers() const { return is61850ServerRunning() && !reportSessions().isEmpty(); }
QVariantList QmlPointMatchTransport::mmsSessionSnapshot() const
{
    QVariantList result;
    for (const auto &session : reportSessions())
        result.append(QVariantMap{{"id", QString::number(session.associationId)},
                                  {"ied", session.iedName}, {"leg", session.networkLeg}});
    return result;
}
QVariantList QmlPointMatchTransport::stationReceiverSnapshot() const
{
    QVariantList result;
    for (const auto &value : m_network->devices()) {
        const auto device = value.toMap();
        const auto role = device.value("role").toString();
        if (!device.value("enabled").toBool() || (role != "remote" && role != "backend")) continue;
        const auto ip = device.value("ip").toString().trimmed();
        const auto ipB = device.value("ipB").toString().trimmed();
        QVariantList sessions;
        for (const auto &session : m_sessions) {
            if (session.remoteIp.isEmpty()) continue;
            if (session.networkLeg == QLatin1String("A") && session.remoteIp != ip) continue;
            if (session.networkLeg == QLatin1String("B") && session.remoteIp != ipB) continue;
            if (session.networkLeg != QLatin1String("A") && session.networkLeg != QLatin1String("B")
                && session.remoteIp != ip && session.remoteIp != ipB) continue;
            sessions.append(QVariantMap{{"id", QString::number(session.associationId)},
                {"remoteIp", session.remoteIp}, {"localIp", session.localIp},
                {"ied", session.iedName}, {"leg", session.networkLeg}, {"accessPoint", session.accessPoint}});
        }
        const int receiverIndex = device.value("receiverIndex").toInt();
        const auto receivers = m_network->receivers();
        auto name = receiverIndex >= 0 && receiverIndex < receivers.size()
            ? receivers[receiverIndex].toMap().value("name").toString() : QString();
        if (name.isEmpty()) name = role == "backend" ? QStringLiteral("监控后台") : QStringLiteral("远动机");
        result.append(QVariantMap{{"id", device.value("id")}, {"name", name}, {"role", role},
                                  {"ip", ip}, {"ipB", ipB}, {"sessions", sessions}});
    }
    return result;
}

QString QmlPointMatchTransport::stationReceiverIssue(const QVariantList &snapshot) const
{
    bool remote = false, backend = false;
    QStringList issues, missingReceivers;
    for (const auto &value : snapshot) {
        const auto device = value.toMap();
        const auto role = device.value("role").toString();
        remote |= role == "remote"; backend |= role == "backend";
        const auto name = device.value("name").toString();
        const auto sessions = device.value("sessions").toList();
        if (sessions.isEmpty()) {
            QStringList expected;
            for (const auto &key : {QStringLiteral("ip"), QStringLiteral("ipB")}) {
                const auto address = device.value(key).toString();
                if (!address.isEmpty())
                    expected.append(QStringLiteral("%1 网 %2").arg(key == "ip" ? "A" : "B", address));
            }
            missingReceivers.append(QStringLiteral("%1 的 61850 MMS 未接入（%2）").arg(name,
                expected.isEmpty() ? QStringLiteral("未配置源 IP")
                                   : QStringLiteral("期望源 IP：") + expected.join(QStringLiteral("、"))));
            continue;
        }
        for (const auto &entry : sessions) {
            const auto expected = entry.toMap();
            const auto id = expected.value("id").toString().toULongLong();
            if (!m_sessions.contains(id)) {
                issues.append(QStringLiteral("%1 的 61850 MMS 连接已断开").arg(name));
                break;
            }
            const auto actual = m_sessions.value(id);
            if (actual.remoteIp != expected.value("remoteIp").toString()
                || actual.localIp != expected.value("localIp").toString()
                || actual.iedName != expected.value("ied").toString()
                || actual.networkLeg != expected.value("leg").toString()
                || actual.accessPoint != expected.value("accessPoint").toString())
            {
                issues.append(QStringLiteral("%1 的 61850 MMS 连接已变化").arg(name));
                break;
            }
        }
    }
    if (!missingReceivers.isEmpty()) {
        QString observation;
        if (m_sessions.isEmpty()) {
            observation = QStringLiteral("当前没有 61850 客户端接入");
        } else {
            QSet<quint64> matched;
            for (const auto &device : snapshot)
                for (const auto &entry : device.toMap().value("sessions").toList())
                    matched.insert(entry.toMap().value("id").toString().toULongLong());
            QStringList other, unmatched;
            for (const auto &s : m_sessions) {
                const auto source = QStringLiteral("%1 %2").arg(
                    s.networkLeg.isEmpty() ? QStringLiteral("未知网侧") : s.networkLeg + QStringLiteral(" 网"),
                    s.remoteIp.isEmpty() ? QStringLiteral("未知源 IP") : s.remoteIp);
                (matched.contains(s.associationId) ? other : unmatched).append(source);
            }
            auto summary = [](QStringList sources) {
                sources.removeDuplicates(); sources.sort();
                const auto limit = 3;
                return sources.mid(0, limit).join(QStringLiteral("、"))
                    + (sources.size() > limit ? QStringLiteral(" 等 %1 个来源").arg(sources.size()) : QString());
            };
            if (!unmatched.isEmpty())
                observation = QStringLiteral("另有未匹配的 MMS 来源：%1，请核对源 IP 和网侧").arg(summary(unmatched));
            if (!other.isEmpty()) {
                if (!observation.isEmpty()) observation += QStringLiteral("；");
                observation += QStringLiteral("其他已匹配设备的来源：%1").arg(summary(other));
            }
        }
        issues.append(missingReceivers);
        issues.append(observation);
    }
    if (!remote) issues.append(QStringLiteral("未启用远动机 61850 接收设备"));
    if (!backend) issues.append(QStringLiteral("未启用监控后台 61850 接收设备"));
    return issues.join(QStringLiteral("；"));
}
bool QmlPointMatchTransport::is61850PointChannelReady(const QString &ref, int) const
{
    if (!hasRequiredReportReceivers()) return false;
    const auto gate = gatewayNetworkTarget(ref);
    if (!gate.isValid() && !m_points.contains(ref)) return false;
    const auto iedName = gate.isValid() ? gate.iedName : m_points.value(ref).iedName;
    for (const auto &a : reportSessions()) if (a.iedName == iedName) return true;
    return false;
}
bool QmlPointMatchTransport::is61850PointReady(const QString &ref, int type) const
{
    return is61850PointChannelReady(ref, type) && m_points.value(ref).scdPointType == type && m_network->server()->hasDataReference(ref);
}
bool QmlPointMatchTransport::readYXValue(const QString &ref, bool &value) const
{
    const auto gate = gatewayNetworkTarget(ref);
    if(gate.isValid()) {
        if(asyncPointReadiness(ref,PointType::YX)!=PointMatchReadiness::Ready)return false;
        value=m_gatewayValues.value(gatewayValueKey(gate),false);return true;
    }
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
    emit mmsWriteReceived(m_references.normalize(reference),value);
}

PointMatchReadiness QmlPointMatchTransport::asyncPointReadiness(const QString &ref,int type) const
{
    if(!is61850ServerRunning())return PointMatchReadiness::ServerStopped;
    const auto gate=gatewayNetworkTarget(ref);
    if(gate.isValid()) {
        if(type!=PointType::YX)return PointMatchReadiness::TypeMismatch;
        for(const auto &entry:m_network->ieds()) {
            const auto ied=entry.toMap();
            if(ied.value("name").toString()==gate.iedName && ied.value("selected").toBool())return PointMatchReadiness::Ready;
        }
        return PointMatchReadiness::ReferenceUnavailable;
    }
    if(!m_points.contains(ref))return PointMatchReadiness::ReferenceUnavailable;
    if(m_points.value(ref).scdPointType!=type)return PointMatchReadiness::TypeMismatch;
    if(!hasRequiredReportReceivers())return PointMatchReadiness::ClientDisconnected;
    if(!is61850PointChannelReady(ref,type))return PointMatchReadiness::IedDisconnected;
    return PointMatchReadiness::Ready;
}
bool QmlPointMatchTransport::isAsyncPointReady(const QString &ref,int type)const
{return asyncPointReadiness(ref,type)==PointMatchReadiness::Ready;}
quint64 QmlPointMatchTransport::requestUpdate(const QString &ref,int type,const QVariant &value,
                                            const QDateTime &timestamp, quint8 quality)
{
    if(!isAsyncPointReady(ref,type))return 0;
    const auto gate=gatewayNetworkTarget(ref);
    const auto id=gate.isValid()
        ? m_network->server()->requestIedNetworkUpdate(gate.iedName,gate.networkLeg,!value.toBool())
        : m_network->server()->requestDataUpdate(m_points.value(ref).iedName,ref,value,quality,timestamp);
    if(id)m_pending.insert(id,{ref,value});
    return id;
}
void QmlPointMatchTransport::cancelUpdate(quint64 id)
{if(m_network->server() && m_pending.contains(id))m_network->server()->cancelDataUpdate(id);}

QVariantList QmlPointMatchTransport::acceptanceChannels() const
{
    QVariantList result;
    const auto channels = m_network->channels();
    const auto fields = m_network->fields();
    for (int i = 0; i < channels.size(); ++i) {
        const auto c = channels[i].toMap();
        if (!c.value("enabled").toBool()) continue;
        QVariantMap channel{{"channel", i}, {"connected", c.value("connected")},
            {"endpoint", QStringLiteral("%1:%2/%3").arg(c.value("ip").toString(),
                fields.value("port104").toString(), fields.value("asdu").toString())}};
        if (fields.value("commonAddressSize").toInt() == 1)
            channel.insert("commonAddressSize", 1);
        result.append(channel);
    }
    return result;
}

quint64 QmlPointMatchTransport::requestInterrogation(int channel)
{
    if(m_interrogations.contains(channel))return 0;
    const auto id=m_network->requestInterrogation(channel);
    if(id)m_interrogations.insert(channel,id);
    return id;
}
void QmlPointMatchTransport::releaseInterrogation(int channel,quint64 id)
{
    if(m_interrogations.value(channel)==id)m_interrogations.remove(channel);
}
