#include "simulation/ui/simu61850controller.h"

#include "projectdata/pointtypes.h"
#include "projectdata/matching/gatewaynetworkpolicy.h"
#include "simulation/models/simu61850model.h"
#include <QScopedValueRollback>

void Simu61850Controller::bindAsyncUpdates()
{
    connect(m_server.get(), &Ported61850Server::dataUpdateDelayed,
            this, &Simu61850Controller::updateDelayed);
    connect(m_server.get(), &Ported61850Server::dataUpdateFinished, this,
        [this](quint64 id, Ported61850Server::DataUpdateResult result) {
            if (m_inboundUpdateRequests.remove(id)) {
                if (result != Ported61850Server::DataUpdateResult::Updated)
                    appendEvent(QStringLiteral("MMS 接收值的异步模型回写未完成，请核查通信日志"));
                return; // 页面已镜像接收值，不能再回写形成重复通知。
            }
            if (!m_pendingUpdates.contains(id))
                return;
            const auto update = m_pendingUpdates.take(id);
            using Result = PointMatchTransport::UpdateResult;
            Result outcome = Result::Rejected;
            switch (result) {
            case Ported61850Server::DataUpdateResult::Updated: outcome = Result::Updated; break;
            case Ported61850Server::DataUpdateResult::Rejected: outcome = Result::Rejected; break;
            case Ported61850Server::DataUpdateResult::Cancelled: outcome = Result::Cancelled; break;
            case Ported61850Server::DataUpdateResult::TimedOut: outcome = Result::TimedOut; break;
            }
            if (outcome == Result::Updated) {
                if (gatewayNetworkTarget(update.reference).isValid()) {
                    // Gate 伪点没有模型行；只在协议确认成功后更新当前网络异常状态。
                    m_gatewayNetworkValues.insert(update.reference.trimmed(), update.value.toBool());
                } else if (m_model) {
                    const int row = m_model->findRowByRef(update.reference);
                    // 页面更新仍发布 dataChanged/GOOSE，但不能重复回写已确认的 MMS 数据。
                    QScopedValueRollback<bool> applying(m_applyingConfirmedUpdate, true);
                    if (row >= 0 && update.pointType == PointType::YX)
                        m_model->setYXValue(row, update.value.toBool(), 0, update.timestamp);
                    else if (row >= 0 && update.pointType == PointType::YC)
                        m_model->setYCSimValue(row, update.value.toDouble(), 0, update.timestamp);
                }
            }
            emit updateFinished(id, outcome);
        });
}

quint64 Simu61850Controller::requestUpdate(const QString &ref, int pointType,
                                          const QVariant &value, const QDateTime &timestamp)
{
    if (!isPointReady(ref, pointType, false))
        return 0;
    const GatewayNetworkTarget networkTarget = gatewayNetworkTarget(ref);
    if (networkTarget.isValid()) {
        // RCD 语义是“网络异常”：分(false)=允许 Client 连接，
        // 合(true)=断开当前连接并拒绝重连，直到置分恢复，因此 enabled 取反。
        const quint64 id = m_server->requestIedNetworkUpdate(
            networkTarget.iedName, networkTarget.networkLeg, !value.toBool());
        if (id)
            m_pendingUpdates.insert(id, {ref, pointType, value, timestamp});
        return id;
    }
    const int row = m_model->findRowByRef(ref);
    const quint64 id = m_server->requestDataUpdate(m_model->pointAt(row).iedName,
                                                  ref, value, 0, timestamp);
    if (id)
        m_pendingUpdates.insert(id, {ref, pointType, value, timestamp});
    return id;
}

void Simu61850Controller::cancelUpdate(quint64 requestId)
{
    if (m_server && m_pendingUpdates.contains(requestId))
        m_server->cancelDataUpdate(requestId);
}
