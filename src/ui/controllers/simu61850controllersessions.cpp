#include "simu61850controller.h"
#include "models/simu61850model.h"
#include "ui/framepreviewbuffer.h"
#include "logging/logcategories.h"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QBrush>
#include <QClipboard>
#include <QDateTime>
#include <QDir>
#include <QFileDialog>
#include <QHeaderView>
#include <QMenu>
#include <QMessageBox>
#include <QSignalBlocker>
#include <QStandardPaths>
#include <QTableWidget>
#include <QTimer>
#include <QListWidget>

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

QStringList frameFunctionFilters()
{
    return {QStringLiteral("总召"), QStringLiteral("变位"),
            QStringLiteral("数据读取"), QStringLiteral("数据写入"),
            QStringLiteral("报告控制"), QStringLiteral("遥控/遥调"),
            QStringLiteral("模型查询"), QStringLiteral("关联"),
            QStringLiteral("MMS通信")};
}

} // namespace

void Simu61850Controller::setupFrameListContextMenu()
{
    QListWidget *list = m_view.frames;
    if (!list)
        return;
    list->setSelectionMode(QAbstractItemView::ExtendedSelection);
    list->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(list, &QListWidget::customContextMenuRequested, list,
            [this, list](const QPoint &pos) {
        if (QListWidgetItem *clicked = list->itemAt(pos); clicked && !clicked->isSelected()) {
            list->clearSelection();
            clicked->setSelected(true);
        }
        QMenu menu(list);
        QAction *copy = menu.addAction(QStringLiteral("复制"));
        QMenu *filterMenu = menu.addMenu(QStringLiteral("筛选报文"));
        auto *filterGroup = new QActionGroup(filterMenu);
        filterGroup->setExclusive(true);
        QAction *showAll = filterMenu->addAction(QStringLiteral("全部报文"));
        showAll->setCheckable(true);
        filterGroup->addAction(showAll);
        const QString activeFilter = m_framePreview ? m_framePreview->functionFilter() : QString();
        showAll->setChecked(activeFilter.isEmpty());
        QList<QAction *> functionActions;
        for (const QString &function : frameFunctionFilters()) {
            QAction *action = filterMenu->addAction(function);
            action->setCheckable(true);
            action->setData(function);
            action->setChecked(activeFilter == function);
            filterGroup->addAction(action);
            functionActions.append(action);
        }
        QAction *exportAll = menu.addAction(QStringLiteral("导出当前显示报文"));
        menu.addSeparator();
        QAction *clear = menu.addAction(QStringLiteral("清空"));
        copy->setEnabled(!list->selectedItems().isEmpty());
        exportAll->setEnabled(m_framePreview && m_framePreview->visibleFrameCount() > 0);
        QAction *selected = menu.exec(list->viewport()->mapToGlobal(pos));
        if (selected == showAll && m_framePreview) {
            m_framePreview->setFunctionFilter(QString());
            return;
        }
        if (functionActions.contains(selected) && m_framePreview) {
            m_framePreview->setFunctionFilter(selected->data().toString());
            return;
        }
        if (selected == copy) {
            QStringList lines;
            for (const QListWidgetItem *item : list->selectedItems())
                lines.append(item->text());
            QApplication::clipboard()->setText(lines.join(QLatin1Char('\n')));
            return;
        }
        if (selected == clear) {
            list->clear();
            return;
        }
        if (selected != exportAll || !m_framePreview)
            return;

        QString directory = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
        if (directory.isEmpty())
            directory = QDir::homePath();
        const QString suggested = QDir(directory).filePath(
            QStringLiteral("IEC61850报文_%1.txt")
                .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss"))));
        const QString path = QFileDialog::getSaveFileName(
            m_window, QStringLiteral("导出当前显示报文"), suggested,
            QStringLiteral("文本文件 (*.txt);;所有文件 (*)"));
        if (path.isEmpty())
            return;
        QString error;
        if (!m_framePreview->exportCurrentFrames(path, &error)) {
            QMessageBox::warning(m_window, QStringLiteral("导出报文"),
                                 QStringLiteral("导出失败：%1").arg(error));
            return;
        }
        QMessageBox::information(m_window, QStringLiteral("导出报文"),
                                 QStringLiteral("已导出 %1 条报文。\n%2")
                                     .arg(m_framePreview->visibleFrameCount())
                                     .arg(QDir::toNativeSeparators(path)));
    });
}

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

void Simu61850Controller::onTrafficSnapshot(
    const PowerComm::Iec61850::ServerTrafficSnapshot &snapshot)
{
    // 停止后到达的最后一批监控数据不能重新填充已清空的页面状态。
    if (!isServerRunning())
        return;
    // 该槽最多每 100ms 一次，生产线程已限制预览数量，不再逐帧排入 GUI 事件队列。
    for (const auto &frame : snapshot.frames) {
        if (m_framePreview)
            m_framePreview->enqueue(frame.data, frame.sent, frame.originalBytes, frame.observedAt,
                                    frameFunctionName(frame.function));
    }
    for (const auto &report : snapshot.reports) {
        m_submittedReports += report.submittedCount;
        const quint64 id = report.association.associationId;
        if (!m_clientAssociations.contains(id))
            continue;
        m_clientSubmittedReportCounts[id] += report.submittedCount;
        m_clientLastReportTimes[id] = report.lastSubmittedAt;
    }
    if (!snapshot.reports.isEmpty())
        scheduleClientSessionTableRefresh();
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
        qCInfo(logComm) << "IEC61850 流量窗口(ms)=" << m_trafficSummaryClock.restart()
                       << "RX=" << m_receivedFrames << "TX=" << m_sentFrames
                       << "报告提交=" << m_submittedReports
                       << "省略预览=" << m_omittedFramePreviews;
        m_receivedFrames = m_sentFrames = m_submittedReports = m_omittedFramePreviews = 0;
    }
}

