#include "simu61850controller.h"
#include "models/simu61850model.h"

#include <QBrush>
#include <QHeaderView>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QTimer>

void Simu61850Controller::updateClientSessionTable()
{
    if (!m_view.clientSessions)
        return;
    const QSignalBlocker blocker(m_view.clientSessions);
    const bool updatesEnabled = m_view.clientSessions->updatesEnabled();
    const bool sortingEnabled = m_view.clientSessions->isSortingEnabled();
    m_view.clientSessions->setUpdatesEnabled(false);
    m_view.clientSessions->setSortingEnabled(false);
    m_view.clientSessions->setRowCount(0);
    const QList<quint64> associationIds = m_clientAssociations.keys();
    for (quint64 associationId : associationIds) {
        const PowerComm::Iec61850::AssociationInfo association =
            m_clientAssociations.value(associationId);
        const int row = m_view.clientSessions->rowCount();
        m_view.clientSessions->insertRow(row);
        const Iec61850ClientRole role = Iec61850ClientReadinessPolicy::roleForRemoteIp(
            association.remoteIp, m_clientReadinessConfig);
        const QSet<QString> reportControls = m_clientReportControls.value(associationId);
        QStringList reportReferences = reportControls.values();
        reportReferences.sort();
        const quint64 submittedCount = m_clientSubmittedReportCounts.value(associationId);
        const QDateTime lastReportAt = m_clientLastReportTimes.value(associationId);
        const QString iedAndLeg = association.networkLeg.isEmpty()
            ? association.iedName
            : QStringLiteral("%1 / %2网").arg(association.iedName, association.networkLeg);
        const QString reportState = reportReferences.isEmpty()
            ? QStringLiteral("未启用")
            : QStringLiteral("已启用（%1）").arg(reportReferences.join(QStringLiteral("；")));
        const QStringList cells{
            Iec61850ClientReadinessPolicy::roleName(role),
            QString::number(associationId), association.remoteIp, iedAndLeg,
            QStringLiteral("已连接"), reportState, QString::number(submittedCount),
            lastReportAt.isValid()
                ? lastReportAt.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz"))
                : QStringLiteral("---")};
        for (int column = 0; column < cells.size(); ++column) {
            auto item = std::make_unique<QTableWidgetItem>(cells.at(column));
            item->setToolTip(cells.at(column));
            if (column == 0) {
                item->setForeground(role == Iec61850ClientRole::Unknown
                    ? QBrush(QColor(200, 110, 0)) : QBrush(Qt::darkGreen));
            } else if (column == 5 && reportReferences.isEmpty()) {
                item->setForeground(QBrush(QColor(200, 110, 0)));
            }
            m_view.clientSessions->setItem(row, column, item.release());
        }
    }
    m_view.clientSessions->setSortingEnabled(sortingEnabled);
    m_view.clientSessions->setUpdatesEnabled(updatesEnabled);
}

void Simu61850Controller::scheduleClientSessionTableRefresh()
{
    if (!m_clientSessionRefreshTimer || m_clientSessionRefreshTimer->isActive())
        return;
    m_clientSessionRefreshTimer->start(200);
}

void Simu61850Controller::refreshAssociationPointState(const QString &iedName)
{
    if (!m_model || iedName.isEmpty())
        return;
    bool connected = false;
    if (isServerRunning()) {
        for (const auto &association : m_clientAssociations) {
            if (association.iedName == iedName) {
                connected = true;
                break;
            }
        }
    }
    // 点操作准入不等待 200ms 的会话表刷新。多客户端/双网断一条时，
    // 只要同 IED 仍有 Association，就不能把它错误地灰显和禁用。
    m_model->setIedRunningState(iedName, connected);
}

