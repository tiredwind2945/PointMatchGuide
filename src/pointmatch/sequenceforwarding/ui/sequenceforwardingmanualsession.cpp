#include "projectdata/pointtypes.h"
#include "sequenceforwardingcontroller.h"
#include "sequenceforwardingtable.h"

#include "store/facade/dbmanager.h"
#include "pointmatch/sequenceforwarding/core/sequenceforwardingengine.h"
#include "ui/widgets/filterheaderview.h"

#include <QDoubleSpinBox>
#include <QLabel>
#include <QMessageBox>
#include <QRadioButton>
#include <QSpinBox>
#include <QPushButton>
#include <QTableWidget>
#include <QTableWidgetItem>

#include <array>

namespace {
constexpr int kColumnSelect = 0;
constexpr int kColumnConfiguredValue = 5;
constexpr int kRoleExecutable = Qt::UserRole + 1;
constexpr int kRoleRcdPointId = Qt::UserRole + 2;

QTableWidget *tableForType(const SequenceForwardingView &view, int pointType)
{
    return pointType == PointType::YX
        ? view.tbw_sequence_forwarding_yx : view.tbw_sequence_forwarding_yc;
}

int rcdPointIdForRow(const QTableWidget *table, int row)
{
    const QTableWidgetItem *selection = table ? table->item(row, kColumnSelect) : nullptr;
    return selection ? selection->data(kRoleRcdPointId).toInt() : 0;
}
} // namespace

void SequenceForwardingController::startManualSession()
{
    if (!isManualTransferMode() || isManualSessionActive()
        || (m_engine && m_engine->isRunning())) {
        return;
    }
    if (!DBManager::instance().isProjectOpen()) {
        setStatusText(PointType::YX, QStringLiteral("请先打开工程。"));
        setStatusText(PointType::YC, QStringLiteral("请先打开工程。"));
        return;
    }

    const QVector<SequenceForwardingItem> snapshot = buildManualSessionSnapshot();
    if (snapshot.isEmpty()) {
        setStatusText(PointType::YX, QStringLiteral("没有可执行的遥信或遥测点。"));
        setStatusText(PointType::YC, QStringLiteral("没有可执行的遥信或遥测点。"));
        return;
    }

    SequenceForwardingConfig config = currentConfig();
    config.transferMode = SequenceForwardingTransferMode::Manual;
    if (!DBManager::instance().saveSequenceForwardingConfig(
            DBManager::instance().currentProjectId(), config)) {
        setStatusText(PointType::YX, QStringLiteral("无法保存发送参数，未开始手动转发。"));
        return;
    }
    // 手动批次没有自动调度间隔或重试；发送值在每次双击时才读取并写入。
    config.sendIntervalMs = 0;
    config.retryCount = 0;
    const int runId = DBManager::instance().beginSequenceForwardingRunWithSnapshot(
        DBManager::instance().currentProjectId(), PointType::Unknown, snapshot, config,
        DBManager::instance().currentUsername());
    if (runId <= 0) {
        setStatusText(PointType::YX, QStringLiteral("无法创建手动转发批次。"));
        return;
    }

    m_manualSessionRunId = runId;
    m_manualSessionQueueByRcdPoint.clear();
    m_manualSessionItems.clear();
    m_manualSessionAttemptCountByQueue.clear();
    m_manualSessionResultStatuses.clear();
    m_manualSessionAcceptanceProgress.clear();
    for (int index = 0; index < snapshot.size(); ++index) {
        const SequenceForwardingItem &item = snapshot.at(index);
        m_manualSessionQueueByRcdPoint.insert(item.rcdPointId, index + 1);
        m_manualSessionItems.insert(item.rcdPointId, item);
    }
    m_manualSessionInterruptionPending = false;
    m_manualDispatchLinkLost = false;
    m_persistenceFailed = false;
    m_appliedTransferModes.clear();
    // 手动批次依靠双击逐点操作。开始前统一展示全部任务，避免既有筛选被锁定后
    // 形成“快照里有点、页面却无点可点”的死路。
    clearTaskFilters(m_view.tbw_sequence_forwarding_yx,
                     m_view.chk_sequence_forwarding_yx_failures_only);
    clearTaskFilters(m_view.tbw_sequence_forwarding_yc,
                     m_view.chk_sequence_forwarding_yc_failures_only);
    setRunStatistics(PointType::YX, 0, 0);
    setRunStatistics(PointType::YC, 0, 0);
    QSet<int> yxIds;
    QSet<int> ycIds;
    for (const SequenceForwardingItem &item : snapshot) {
        if (item.pointType == PointType::YX)
            yxIds.insert(item.rcdPointId);
        else if (item.pointType == PointType::YC)
            ycIds.insert(item.rcdPointId);
    }
    for (int pointType : {PointType::YX, PointType::YC}) {
        // 两类点共用一个手动批次；开始后统一清除上轮结果，表格只表达本轮进度。
        SequenceForwardingTable::beginRun(
            tableForType(m_view, pointType),
            pointType == PointType::YX ? yxIds : ycIds, true);
        setStatusText(pointType, QStringLiteral("手动转发已开始，双击主站点名发送。"));
    }
    updateActionButtons();
}

QString SequenceForwardingController::manualSessionWarningText(
    const SequenceForwardingManualSessionProgress &progress) const
{
    QStringList lines;
    const auto appendType = [&lines](const QString &name,
                                     const SequenceForwardingManualTypeProgress &type) {
        if (type.totalCount <= 0 || type.unattemptedCount <= 0)
            return;
        if (type.attemptedCount == 0) {
            lines.append(QStringLiteral("%1：0/%2，尚未开始").arg(name).arg(type.totalCount));
        } else {
            lines.append(QStringLiteral("%1：已尝试 %2/%3，%4 点未转发")
                             .arg(name).arg(type.attemptedCount).arg(type.totalCount)
                             .arg(type.unattemptedCount));
        }
    };
    appendType(QStringLiteral("遥信"), progress.yx);
    appendType(QStringLiteral("遥测"), progress.yc);
    if (progress.yx.singleStateCount > 0) {
        lines.append(QStringLiteral("遥信：%1 点只成功发送过分、合其中一种状态")
                         .arg(progress.yx.singleStateCount));
    }
    return lines.join(QLatin1Char('\n'));
}

void SequenceForwardingController::requestFinishManualSession()
{
    if (!isManualSessionActive() || (m_engine && m_engine->isRunning()))
        return;
    const auto results = DBManager::instance().loadSequenceForwardingResults(
        m_manualSessionRunId);
    const auto attempts = DBManager::instance().loadSequenceForwardingAttempts(
        m_manualSessionRunId);
    const auto progress = SequenceForwardingPolicy::summarizeManualSession(results, attempts);
    if (!progress.hasAnyAttempt() || progress.hasCoverageWarning()) {
        QString detail = manualSessionWarningText(progress);
        if (!progress.hasAnyAttempt()) {
            detail = QStringLiteral("本轮没有产生任何发送记录，结束后不会生成报告。")
                + (detail.isEmpty() ? QString() : QLatin1Char('\n') + detail);
        } else {
            detail += QStringLiteral("\n\n是否仍然结束并生成未完成报告？");
        }
        if (!confirmIncompleteManualSession(detail))
            return;
    }

    if (!progress.hasAnyAttempt()) {
        if (!DBManager::instance().discardEmptySequenceForwardingRun(m_manualSessionRunId)) {
            setStatusText(PointType::YX, QStringLiteral("无法取消空手动批次，请检查数据库。"));
            return;
        }
        clearManualSessionState();
        applyAcceptanceStatuses(tableForType(m_view, PointType::YX), PointType::YX);
        applyAcceptanceStatuses(tableForType(m_view, PointType::YC), PointType::YC);
        updateActionButtons();
        return;
    }

    const SequenceForwardingRunRecord summary = SequenceForwardingPolicy::summarizeResults(
        SequenceForwardingRunRecord(), results);
    const QString state = progress.hasCoverageWarning()
        ? QStringLiteral("MANUALLY_ENDED_INCOMPLETE")
        : summary.failedCount > 0 ? QStringLiteral("COMPLETED_WITH_ERRORS")
                                  : QStringLiteral("COMPLETED");
    finishManualSession(state);
}

bool SequenceForwardingController::confirmIncompleteManualSession(const QString &detail) const
{
    if (m_manualSessionConfirmation)
        return m_manualSessionConfirmation(detail);

    QMessageBox box(m_view.tbw_sequence_forwarding_yx);
    box.setIcon(QMessageBox::Warning);
    box.setWindowTitle(QStringLiteral("结束手动转发"));
    box.setText(QStringLiteral("本轮手动转发尚未完成"));
    box.setInformativeText(detail);
    QPushButton *continueButton = box.addButton(
        QStringLiteral("返回继续转发"), QMessageBox::RejectRole);
    QPushButton *finishButton = box.addButton(
        QStringLiteral("仍然结束"), QMessageBox::DestructiveRole);
    box.setDefaultButton(continueButton);
    box.exec();
    return box.clickedButton() == finishButton;
}

bool SequenceForwardingController::finishManualSession(const QString &state)
{
    if (!isManualSessionActive())
        return true;
    const int runId = m_manualSessionRunId;
    const auto results = DBManager::instance().loadSequenceForwardingResults(runId);
    const auto attempts = DBManager::instance().loadSequenceForwardingAttempts(runId);
    if (attempts.isEmpty() && state != QLatin1String("PERSISTENCE_FAILED")) {
        if (!DBManager::instance().discardEmptySequenceForwardingRun(runId))
            return false;
        clearManualSessionState();
        applyAcceptanceStatuses(tableForType(m_view, PointType::YX), PointType::YX);
        applyAcceptanceStatuses(tableForType(m_view, PointType::YC), PointType::YC);
        updateActionButtons();
        return true;
    }
    const auto summary = SequenceForwardingPolicy::summarizeResults(
        SequenceForwardingRunRecord(), results);
    if (!DBManager::instance().finishSequenceForwardingRun(
            runId, state, summary.processedCount, summary.succeededCount,
            summary.failedCount)) {
        setStatusText(PointType::YX, QStringLiteral("手动转发记录收口失败，请检查数据库。"));
        setStatusText(PointType::YC, QStringLiteral("手动转发记录收口失败，请检查数据库。"));
        return false;
    }
    clearManualSessionState();
    setStatusText(PointType::YX, QStringLiteral("手动转发已结束，报告已生成。"));
    setStatusText(PointType::YC, QStringLiteral("手动转发已结束，报告已生成。"));
    emit reportDataChanged(runId);
    updateActionButtons();
    return true;
}

void SequenceForwardingController::interruptManualSession()
{
    if (!isManualSessionActive())
        return;
    m_manualSessionInterruptionPending = true;
    if (m_engine && m_engine->isRunning()) {
        m_engine->stop();
        return;
    }
    finishManualSession(QStringLiteral("INTERRUPTED"));
}

void SequenceForwardingController::clearManualSessionState()
{
    m_manualSessionRunId = 0;
    m_manualSessionQueueByRcdPoint.clear();
    m_manualSessionItems.clear();
    m_manualSessionAttemptCountByQueue.clear();
    m_manualSessionResultStatuses.clear();
    m_manualSessionAcceptanceProgress.clear();
    m_activeManualAttemptOffset = 0;
    m_manualSessionInterruptionPending = false;
    m_manualDispatchLinkLost = false;
    m_appliedTransferModes.clear();
}

int SequenceForwardingController::persistedQueueIndex(int engineQueueIndex,
                                                      int rcdPointId) const
{
    if (isManualSessionActive() && m_activeRunId == m_manualSessionRunId)
        return m_manualSessionQueueByRcdPoint.value(rcdPointId);
    return engineQueueIndex;
}

QVector<SequenceForwardingItem> SequenceForwardingController::buildManualSessionSnapshot() const
{
    QVector<SequenceForwardingItem> snapshot;
    for (int pointType : {PointType::YX, PointType::YC}) {
        QSet<int> executableIds;
        QTableWidget *table = tableForType(m_view, pointType);
        for (int row = 0; row < table->rowCount(); ++row) {
            const QTableWidgetItem *selection = table->item(row, kColumnSelect);
            const int rcdPointId = rcdPointIdForRow(table, row);
            if (selection && rcdPointId > 0
                && selection->data(kRoleExecutable).toBool()) {
                executableIds.insert(rcdPointId);
            }
        }
        snapshot += buildItems(pointType, executableIds);
    }
    return snapshot;
}

bool SequenceForwardingController::isManualTransferMode() const
{
    return m_view.rdo_sequence_forwarding_manual->isChecked();
}

void SequenceForwardingController::applyTransferMode(int pointType)
{
    const bool manual = isManualTransferMode();
    const bool running = (m_engine && m_engine->isRunning()) || isManualSessionActive();
    const auto mode = qMakePair(manual, running);
    if (m_appliedTransferModes.contains(pointType)
        && m_appliedTransferModes.value(pointType) == mode)
        return;
    m_appliedTransferModes.insert(pointType, mode);
    QTableWidget *table = tableForType(m_view, pointType);
    // 选择列只用于组织自动队列；手动批次固定覆盖全部可执行点，直接隐藏更清晰。
    if (auto *header = qobject_cast<FilterHeaderView *>(table->horizontalHeader()))
        header->setSectionAlwaysHidden(kColumnSelect, manual);
    else
        table->setColumnHidden(kColumnSelect, manual);
    table->setColumnHidden(kColumnConfiguredValue, !manual);

    if (pointType == PointType::YX) {
        for (QWidget *widget : {static_cast<QWidget *>(m_view.lbl_sequence_forwarding_interval),
                                static_cast<QWidget *>(m_view.spb_sequence_forwarding_interval),
                                static_cast<QWidget *>(m_view.lbl_sequence_forwarding_retry),
                                static_cast<QWidget *>(m_view.spb_sequence_forwarding_retry),
                                static_cast<QWidget *>(m_view.lbl_sequence_forwarding_yx_rule)}) {
            widget->setVisible(!manual);
            widget->setEnabled(!manual && !running);
        }
    } else {
        for (QWidget *widget : {static_cast<QWidget *>(m_view.lbl_sequence_forwarding_yc_interval),
                                static_cast<QWidget *>(m_view.spb_sequence_forwarding_yc_interval),
                                static_cast<QWidget *>(m_view.lbl_sequence_forwarding_yc_retry),
                                static_cast<QWidget *>(m_view.spb_sequence_forwarding_yc_retry)}) {
            widget->setVisible(!manual);
            widget->setEnabled(!manual && !running);
        }
        // 偏移量同时服务手动和自动遥测，两种模式都应可直接查看和修改。
        for (QWidget *widget : {static_cast<QWidget *>(m_view.lbl_sequence_forwarding_yc_offset),
                                static_cast<QWidget *>(m_view.dsb_sequence_forwarding_yc_offset)}) {
            widget->setVisible(true);
            widget->setEnabled(!running);
        }
    }
    // 手动模式只保留双击单点入口；多选启动、暂停和停止仅供自动转发使用。
    const auto automaticButtons = pointType == PointType::YX
        ? std::array<QPushButton *, 3>{m_view.btn_sequence_forwarding_yx_start,
                                      m_view.btn_sequence_forwarding_yx_pause,
                                      m_view.btn_sequence_forwarding_yx_stop}
        : std::array<QPushButton *, 3>{m_view.btn_sequence_forwarding_yc_start,
                                      m_view.btn_sequence_forwarding_yc_pause,
                                      m_view.btn_sequence_forwarding_yc_stop};
    for (QPushButton *button : automaticButtons) {
        button->setVisible(!manual);
    }
    m_view.btn_sequence_forwarding_manual_session->setVisible(manual);
    QPushButton *startButton = pointType == PointType::YX
        ? m_view.btn_sequence_forwarding_yx_start : m_view.btn_sequence_forwarding_yc_start;
    startButton->setText(QStringLiteral("开始自动转发"));
}
