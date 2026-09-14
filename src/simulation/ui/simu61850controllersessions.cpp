#include "simulation/ui/simu61850controller.h"
#include "simulation/core/simu61850framepolicy.h"
#include "simulation/models/simu61850model.h"
#include "ui/widgets/framepreviewwidget.h"
#include "logging/logcategories.h"
#include "logging/performancelog.h"

#include <QBrush>
#include <QDateTime>
#include <QHeaderView>
#include <QJsonObject>
#include <QPalette>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QTimer>

namespace {

QString frameFunctionName(PowerComm::Iec61850::TrafficFrameFunction function)
{
    using Function = PowerComm::Iec61850::TrafficFrameFunction;
    switch (function) {
    case Function::Association: return QStringLiteral("关联");
    case Function::ModelQuery: return QStringLiteral("模型查询");
    case Function::Read: return QStringLiteral("数据读取");
    case Function::Write: return QStringLiteral("数据写入");
    case Function::ReportControl: return QStringLiteral("报告控制");
    case Function::Control: return QStringLiteral("遥控/遥调");
    case Function::DataChange: return QStringLiteral("变位");
    case Function::GeneralInterrogation: return QStringLiteral("总召");
    case Function::Unknown: return QStringLiteral("MMS通信");
    }
    return QStringLiteral("MMS通信");
}

} // namespace

void Simu61850Controller::setupFrameListContextMenu()
{
    if (m_view.frames)
        m_view.frames->configure(simu61850FrameFunctionFilters(),
                                 QStringLiteral("IEC61850报文"));
}

void Simu61850Controller::updateClientSessionTable()
{
    if (!m_view.clientSessions)
        return;
    if (!m_clientSessionRowsDirty && !m_clientSessionStatsDirty
        && m_clientSessionStateDirtyIds.isEmpty())
        return;
    // 61850 高级页长期隐藏时只保留最新状态，不触发 QTableWidget 布局和绘制。
    if (!m_view.clientSessions->isVisible())
        return;

    const QList<quint64> associationIds = m_clientAssociations.keys();
    const bool rebuildRows = m_clientSessionRowsDirty
        || associationIds != m_clientSessionRowIds
        || m_view.clientSessions->rowCount() != associationIds.size();
    const QSignalBlocker blocker(m_view.clientSessions);
    const bool updatesEnabled = m_view.clientSessions->updatesEnabled();
    m_view.clientSessions->setUpdatesEnabled(false);
    if (rebuildRows)
        m_view.clientSessions->setRowCount(associationIds.size());

    const auto setCell = [this](int row, int column, const QString &text) {
        QTableWidgetItem *item = m_view.clientSessions->item(row, column);
        if (!item) {
            item = new QTableWidgetItem;
            m_view.clientSessions->setItem(row, column, item);
        }
        if (item->text() != text)
            item->setText(text);
        if (item->toolTip() != text)
            item->setToolTip(text);
        return item;
    };

    for (int row = 0; row < associationIds.size(); ++row) {
        const quint64 associationId = associationIds.at(row);
        const quint64 submittedCount = m_clientSubmittedReportCounts.value(associationId);
        const QDateTime lastReportAt = m_clientLastReportTimes.value(associationId);
        if (rebuildRows) {
            const PowerComm::Iec61850::AssociationInfo association =
                m_clientAssociations.value(associationId);
            const Iec61850ClientRole role = Iec61850ClientReadinessPolicy::roleForRemoteIp(
                association.remoteIp, m_clientReadinessConfig);
            const int reportControlCount = m_clientReportControls.value(associationId).size();
            const QString iedAndLeg = association.networkLeg.isEmpty()
                ? association.iedName
                : QStringLiteral("%1 / %2网").arg(association.iedName, association.networkLeg);
            const QString reportState = reportControlCount == 0
                ? QStringLiteral("未启用")
                : QStringLiteral("已启用（%1 条）").arg(reportControlCount);
            const QStringList cells{
                Iec61850ClientReadinessPolicy::roleName(role),
                QString::number(associationId), association.remoteIp, iedAndLeg,
                QStringLiteral("已连接"), reportState};
            for (int column = 0; column < cells.size(); ++column) {
                QTableWidgetItem *item = setCell(row, column, cells.at(column));
                if (column == 0) {
                    item->setForeground(role == Iec61850ClientRole::Unknown
                        ? QBrush(QColor(200, 110, 0)) : QBrush(Qt::darkGreen));
                } else if (column == 5) {
                    item->setForeground(reportControlCount == 0
                        ? QBrush(QColor(200, 110, 0))
                        : QBrush(m_view.clientSessions->palette().color(QPalette::Text)));
                }
            }
        } else if (m_clientSessionStateDirtyIds.contains(associationId)) {
            const int reportControlCount = m_clientReportControls.value(associationId).size();
            QTableWidgetItem *item = setCell(
                row, 5, reportControlCount == 0 ? QStringLiteral("未启用")
                                                : QStringLiteral("已启用（%1 条）")
                                                      .arg(reportControlCount));
            item->setForeground(reportControlCount == 0
                ? QBrush(QColor(200, 110, 0))
                : QBrush(m_view.clientSessions->palette().color(QPalette::Text)));
        }
        setCell(row, 6, QString::number(submittedCount));
        setCell(row, 7, lastReportAt.isValid()
            ? lastReportAt.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz"))
            : QStringLiteral("---"));
    }
    m_clientSessionRowIds = associationIds;
    m_clientSessionRowsDirty = false;
    m_clientSessionStatsDirty = false;
    m_clientSessionStateDirtyIds.clear();
    m_view.clientSessions->setUpdatesEnabled(updatesEnabled);
}

void Simu61850Controller::scheduleClientSessionTableRefresh()
{
    if (!m_clientSessionRefreshTimer || m_clientSessionRefreshTimer->isActive())
        return;
    // 会话统计用于观测，不参与转发门禁；1 秒合并足以保持可读性，并显著降低
    // 300+ Association 周期报告时的主线程表格更新频率。
    m_clientSessionRefreshTimer->start(1000);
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

void Simu61850Controller::onTrafficSnapshot(
    const PowerComm::Iec61850::ServerTrafficSnapshot &snapshot)
{
    // 停止后到达的最后一批监控数据不能重新填充已清空的页面状态。
    if (!isServerRunning())
        return;
    // 该槽最多每 200ms 一次，生产线程已限制预览数量，不再逐帧排入 GUI 事件队列。
    for (const auto &frame : snapshot.frames) {
        if (m_view.frames)
            m_view.frames->enqueueFrame(frame.data, frame.sent, frame.originalBytes,
                                        frame.observedAt, frameFunctionName(frame.function));
    }
    for (const auto &report : snapshot.reports) {
        m_submittedReports += report.submittedCount;
        const quint64 id = report.association.associationId;
        if (!m_clientAssociations.contains(id))
            continue;
        m_clientSubmittedReportCounts[id] += report.submittedCount;
        m_clientLastReportTimes[id] = report.lastSubmittedAt;
    }
    if (!snapshot.reports.isEmpty()) {
        m_clientSessionStatsDirty = true;
        scheduleClientSessionTableRefresh();
    }
    m_receivedFrames += snapshot.receivedFrames;
    m_sentFrames += snapshot.sentFrames;
    m_omittedFramePreviews += snapshot.omittedPreviews;
    if (m_view.frames) {
        m_view.frames->setToolTip(QStringLiteral(
            "报文为限量预览；最近统计窗口省略 %1 帧（含总召）。详情见通信日志；日志过载会单独提示。")
                                    .arg(m_omittedFramePreviews));
    }
    if (!m_trafficSummaryClock.isValid())
        m_trafficSummaryClock.start();
    if (m_trafficSummaryClock.elapsed() >= 5000) {
        // 低频统计为现场抓包排查提供流量范围，不逐帧向日志窗口和事件列表广播。
        const qint64 windowMs = m_trafficSummaryClock.restart();
        const QJsonObject fields{
            {QStringLiteral("server_session"), m_performanceServerSessionId},
            {QStringLiteral("window_ms"), double(windowMs)},
            {QStringLiteral("active_associations"), m_clientAssociations.size()},
            {QStringLiteral("received_frames"), double(m_receivedFrames)},
            {QStringLiteral("sent_frames"), double(m_sentFrames)},
            {QStringLiteral("submitted_reports"), double(m_submittedReports)},
            {QStringLiteral("omitted_previews"), double(m_omittedFramePreviews)},
            {QStringLiteral("received_frames_per_second"), windowMs > 0
                 ? double(m_receivedFrames) * 1000.0 / double(windowMs) : 0.0},
            {QStringLiteral("sent_frames_per_second"), windowMs > 0
                 ? double(m_sentFrames) * 1000.0 / double(windowMs) : 0.0}
        };
        qCInfo(PointMatchGuide::Logging::iec61850PerformanceCategory).noquote()
            << performanceLogEvent(QStringLiteral("traffic_window"), fields);
        m_receivedFrames = m_sentFrames = m_submittedReports = m_omittedFramePreviews = 0;
    }
}

