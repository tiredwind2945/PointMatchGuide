#include "sequenceforwardingcontroller.h"

#include "core/sequenceforwardingengine.h"
#include "core/sequenceforwardingpolicy.h"
#include "custom_widgets/filterheaderview.h"
#include "dbmanager.h"
#include "ui/simuuihelper.h"
#include "ui_mainwindow.h"

#include <QAbstractItemView>
#include <algorithm>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDoubleSpinBox>
#include <QHash>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QSet>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QApplication>
#include <QMessageBox>

#include <memory>

namespace {

constexpr int kColumnSelect = 0;
constexpr int kColumnOrder = 1;
constexpr int kColumnPointNo = 2;
constexpr int kColumnName = 3;
constexpr int kColumnRcdReference = 4;
constexpr int kColumnScdReference = 5;
constexpr int kColumnIedName = 6;
constexpr int kColumnMappingStatus = 7;
constexpr int kColumnExecutionStatus = 8;
constexpr int kColumnSentValue = 9;
constexpr int kColumnReason = 10;
constexpr int kColumnFinishedAt = 11;
constexpr int kRoleExecutable = Qt::UserRole + 1;

void setTextItem(QTableWidget *table, int row, int column, const QString &text)
{
    auto item = std::make_unique<QTableWidgetItem>(text);
    table->setItem(row, column, item.release());
}

QTableWidget *tableForType(Ui::MainWindow *ui, int pointType)
{
    return pointType == PointType::YX
        ? ui->tbw_sequence_forwarding_yx : ui->tbw_sequence_forwarding_yc;
}

QLabel *statusForType(Ui::MainWindow *ui, int pointType)
{
    return pointType == PointType::YX
        ? ui->lbl_sequence_forwarding_yx_status : ui->lbl_sequence_forwarding_yc_status;
}

}  // namespace

SequenceForwardingController::SequenceForwardingController(Ui::MainWindow *ui,
                                                           SequenceForwardingEngine *engine)
    : QObject(nullptr)
    , ui(ui)
    , m_engine(engine)
{
}

void SequenceForwardingController::init()
{
    setupTable(ui->tbw_sequence_forwarding_yx);
    setupTable(ui->tbw_sequence_forwarding_yc);
    setupFilterHeader(ui->tbw_sequence_forwarding_yx);
    setupFilterHeader(ui->tbw_sequence_forwarding_yc);

    connect(ui->btn_sequence_forwarding_yx_start, &QPushButton::clicked, this,
            [this]() { startCurrentType(PointType::YX); });
    connect(ui->btn_sequence_forwarding_yc_start, &QPushButton::clicked, this,
            [this]() { startCurrentType(PointType::YC); });
    const auto pauseOrResume = [this]() {
        if (!m_engine)
            return;
        if (m_engine->isPaused())
            m_engine->resume();
        else
            m_engine->pause();
        updateActionButtons();
    };
    connect(ui->btn_sequence_forwarding_yx_pause, &QPushButton::clicked, this, pauseOrResume);
    connect(ui->btn_sequence_forwarding_yc_pause, &QPushButton::clicked, this, pauseOrResume);
    const auto stop = [this]() {
        if (m_engine)
            m_engine->stop();
    };
    connect(ui->btn_sequence_forwarding_yx_stop, &QPushButton::clicked, this, stop);
    connect(ui->btn_sequence_forwarding_yc_stop, &QPushButton::clicked, this, stop);
    connect(ui->tbw_sequence_forwarding_yx, &QTableWidget::itemChanged,
            this, &SequenceForwardingController::updateActionButtons);
    connect(ui->tbw_sequence_forwarding_yc, &QTableWidget::itemChanged,
            this, &SequenceForwardingController::updateActionButtons);
    connect(ui->spb_sequence_forwarding_interval,
            QOverload<int>::of(&QSpinBox::valueChanged), this,
            &SequenceForwardingController::saveConfig);
    connect(ui->dsb_sequence_forwarding_yc_offset,
            QOverload<double>::of(&QDoubleSpinBox::valueChanged), this,
            &SequenceForwardingController::saveConfig);
    connect(ui->spb_sequence_forwarding_retry,
            QOverload<int>::of(&QSpinBox::valueChanged), this,
            &SequenceForwardingController::saveConfig);

    if (m_engine) {
        connect(m_engine, &SequenceForwardingEngine::pointStarted, this,
                [this](int index, int total, const SequenceForwardingItem &item) {
                    QTableWidget *table = tableForType(ui, item.pointType);
                    for (int row = 0; row < table->rowCount(); ++row) {
                        if (table->item(row, kColumnOrder)->data(Qt::UserRole).toInt()
                            == item.rcdPointId) {
                            table->item(row, kColumnExecutionStatus)->setText(
                                QStringLiteral("执行中（%1/%2）").arg(index).arg(total));
                            table->selectRow(row);
                            table->scrollToItem(table->item(row, kColumnExecutionStatus),
                                                QAbstractItemView::PositionAtCenter);
                            break;
                        }
                    }
                    setStatusText(item.pointType, QStringLiteral("正在转发：%1（%2/%3）")
                                  .arg(item.pointName).arg(index).arg(total));
                });
        connect(m_engine, &SequenceForwardingEngine::pointFinished,
                this, [this](const SequenceForwardingResult &result) {
                    updateRowState(result);
                    persistResult(result);
                });
        connect(m_engine, &SequenceForwardingEngine::attemptRecorded,
                this, &SequenceForwardingController::persistAttempt);
        connect(m_engine, &SequenceForwardingEngine::finished, this,
                [this](int total, int completed, int succeeded, int failed,
                       SequenceForwardingFinishReason reason) {
                    const QString summary = reason == SequenceForwardingFinishReason::Completed
                        ? QStringLiteral("转发完成：%1/%2，成功：%3，失败：%4")
                              .arg(completed).arg(total).arg(succeeded).arg(failed)
                        : QStringLiteral("转发已停止：已处理：%1/%2，成功：%3，失败：%4")
                              .arg(completed).arg(total).arg(succeeded).arg(failed);
                    const int activeType = m_activePointType;
                    if (m_persistenceFailed)
                        setStatusText(activeType,
                                      QStringLiteral("转发已停止：运行记录保存失败，请检查数据库。"));
                    else
                        setStatusText(activeType, summary);
                    finishActiveRun(total, completed, succeeded, failed, reason);
                    updateActionButtons();
                    if (reason == SequenceForwardingFinishReason::Completed) {
                        QMessageBox box(QApplication::activeWindow());
                        box.setWindowTitle(QStringLiteral("顺序转发完成"));
                        box.setText(QStringLiteral("顺序转发已完成：%1 个点，成功 %2 个，失败 %3 个。")
                                    .arg(total).arg(succeeded).arg(failed));
                        QPushButton *okButton = box.addButton(QStringLiteral("确定"),
                                                               QMessageBox::AcceptRole);
                        QPushButton *reportButton = box.addButton(QStringLiteral("跳转报告"),
                                                                   QMessageBox::ActionRole);
                        box.exec();
                        if (box.clickedButton() == reportButton)
                            emit reportNavigationRequested();
                        Q_UNUSED(okButton)
                    }
                });
        connect(m_engine, &SequenceForwardingEngine::readinessChanged,
                this, [this](bool) { updateActionButtons(); });
        connect(m_engine, &SequenceForwardingEngine::stateChanged,
                this, [this](const QString &) { updateActionButtons(); });
    }
    reset();
}

void SequenceForwardingController::reloadTaskTables()
{
    // 运行队列已是不可变快照；运行中重载页面会掩盖实时状态，留待任务结束后刷新。
    if (m_engine && m_engine->isRunning())
        return;
    loadConfig();
    reloadTaskTable(ui->tbw_sequence_forwarding_yx, PointType::YX);
    reloadTaskTable(ui->tbw_sequence_forwarding_yc, PointType::YC);
    updateActionButtons();
}

void SequenceForwardingController::reset()
{
    if (m_engine && m_engine->isRunning())
        m_engine->stop();
    ui->tbw_sequence_forwarding_yx->setRowCount(0);
    ui->tbw_sequence_forwarding_yc->setRowCount(0);
    ui->lbl_sequence_forwarding_yx_status->setText(QStringLiteral("就绪：等待加载遥信顺序任务。"));
    ui->lbl_sequence_forwarding_yc_status->setText(QStringLiteral("就绪：等待加载遥测顺序任务。"));
    m_activeRunId = 0;
    m_activeProjectId = 0;
    m_activePointType = PointType::Unknown;
    m_persistenceFailed = false;
    updateActionButtons();
}

void SequenceForwardingController::setupTable(QTableWidget *table)
{
    table->setColumnCount(12);
    table->setHorizontalHeaderLabels({
        QStringLiteral("选择"), QStringLiteral("顺序"), QStringLiteral("RCD点号"),
        QStringLiteral("点名"), QStringLiteral("RCD Reference"),
        QStringLiteral("61850 Reference"), QStringLiteral("IED"), QStringLiteral("映射状态"),
        QStringLiteral("执行状态"), QStringLiteral("发送值"), QStringLiteral("原因"),
        QStringLiteral("完成时间")});
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setAlternatingRowColors(true);
    table->setSortingEnabled(false);
    table->verticalHeader()->setVisible(false);
    table->horizontalHeader()->setStretchLastSection(true);
}

void SequenceForwardingController::setupFilterHeader(QTableWidget *table)
{
    auto *filterHeader = new FilterHeaderView(Qt::Horizontal, table);
    table->setHorizontalHeader(filterHeader);
    filterHeader->setSortIndicatorShown(false);
    connect(filterHeader, &FilterHeaderView::filterTextChanged, this,
            [this, table](int column, const QString &text) {
        const QString filter = text.trimmed();
        if (filter.isEmpty())
            m_columnFilters[table].remove(column);
        else
            m_columnFilters[table].insert(column, filter);
        refilterTable(table);
    });
}

void SequenceForwardingController::refilterTable(QTableWidget *table)
{
    const auto filters = m_columnFilters.value(table);
    for (int row = 0; row < table->rowCount(); ++row) {
        bool visible = true;
        for (auto it = filters.cbegin(); visible && it != filters.cend(); ++it) {
            const QTableWidgetItem *item = table->item(row, it.key());
            visible = item && item->text().contains(it.value(), Qt::CaseInsensitive);
        }
        table->setRowHidden(row, !visible);
    }
}

void SequenceForwardingController::reloadTaskTable(QTableWidget *table, int pointType)
{
    table->blockSignals(true);
    table->setRowCount(0);
    QLabel *statusLabel = statusForType(ui, pointType);

    if (!DBManager::instance().isProjectOpen()) {
        statusLabel->setText(QStringLiteral("未打开工程。"));
        table->blockSignals(false);
        return;
    }

    const int projectId = DBManager::instance().currentProjectId();
    const auto rcdPoints = DBManager::instance().loadRcdPoints(projectId);
    const auto mappings = DBManager::instance().loadPointMappings(projectId);
    QHash<int, QVector<PointMappingRecord>> mappingsByRcdPointId;
    for (const auto &mapping : mappings) {
        if (mapping.rcdPointId > 0)
            mappingsByRcdPointId[mapping.rcdPointId].append(mapping);
    }

    int executableCount = 0;
    int unmappedCount = 0;
    for (const auto &rcd : rcdPoints) {
        if (rcd.pointType != pointType)
            continue;

        const auto candidates = mappingsByRcdPointId.value(rcd.id);
        PointMappingRecord mapping = candidates.value(0);
        if (candidates.size() > 1)
            mapping.mappingStatus = QStringLiteral("CONFLICT");
        // 可执行性判定下沉至 Policy 纯函数，返回稳定原因代码（需求 7 节）。
        const QString code = SequenceForwardingPolicy::executabilityCode(
            pointType, rcd, mapping);
        QString executionState = QStringLiteral("可执行");
        bool executable = code.isEmpty();
        if (!executable) {
            executionState = QStringLiteral("不可执行");
            if (code == QStringLiteral("UNMAPPED"))
                ++unmappedCount;
        } else {
            ++executableCount;
        }

        const int row = table->rowCount();
        table->insertRow(row);
        auto selectItem = std::make_unique<QTableWidgetItem>();
        selectItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable);
        selectItem->setCheckState(executable ? Qt::Checked : Qt::Unchecked);
        // 执行状态会在运行后改写；可执行资格单独保存，保证完成后可再次发起新一轮任务。
        selectItem->setData(kRoleExecutable, executable);
        table->setItem(row, kColumnSelect, selectItem.release());
        setTextItem(table, row, kColumnOrder, QString::number(rcd.orderIndex));
        setTextItem(table, row, kColumnPointNo, QString::number(rcd.pointNo));
        setTextItem(table, row, kColumnName, rcd.name);
        setTextItem(table, row, kColumnRcdReference, rcd.reference);
        setTextItem(table, row, kColumnScdReference, mapping.scdReference);
        // 显示映射目标 IED，方便操作人员确认逐点转发的目标设备。
        setTextItem(table, row, kColumnIedName, mapping.iedName);
        setTextItem(table, row, kColumnMappingStatus,
                    candidates.size() > 1 ? QStringLiteral("映射冲突")
                    : mapping.id > 0 && mapping.scdPointId > 0
                        ? QStringLiteral("RCD→SCD 已关联")
                        : QStringLiteral("未建立映射"));
        setTextItem(table, row, kColumnExecutionStatus, executionState);
        setTextItem(table, row, kColumnSentValue, {});
        setTextItem(table, row, kColumnReason, code);
        setTextItem(table, row, kColumnFinishedAt, {});

        // Engine 按此稳定 ID 创建快照，不依赖 UI 中的行号或当前显示排序。
        table->item(row, kColumnOrder)->setData(Qt::UserRole, rcd.id);
        table->item(row, kColumnScdReference)->setData(Qt::UserRole, mapping.id);
    }

    const QString typeName = pointType == PointType::YX
        ? QStringLiteral("遥信") : QStringLiteral("遥测");
    resizeTableColumnsToContents(table);
    table->horizontalHeader()->setStretchLastSection(true);
    refilterTable(table);
    statusLabel->setText(QStringLiteral("%1总数：%2，可执行：%3，未映射：%4")
                         .arg(typeName)
                         .arg(table->rowCount())
                         .arg(executableCount)
                         .arg(unmappedCount));
    table->blockSignals(false);
}

SequenceForwardingConfig SequenceForwardingController::currentConfig() const
{
    SequenceForwardingConfig config;
    config.sendIntervalMs = ui->spb_sequence_forwarding_interval->value();
    config.ycValueOffset = ui->dsb_sequence_forwarding_yc_offset->value();
    config.retryCount = ui->spb_sequence_forwarding_retry->value();
    return config;
}

void SequenceForwardingController::loadConfig()
{
    if (!DBManager::instance().isProjectOpen())
        return;
    const SequenceForwardingConfig config = DBManager::instance().loadSequenceForwardingConfig(
        DBManager::instance().currentProjectId());
    const QSignalBlocker intervalBlocker(ui->spb_sequence_forwarding_interval);
    const QSignalBlocker ycBlocker(ui->dsb_sequence_forwarding_yc_offset);
    const QSignalBlocker retryBlocker(ui->spb_sequence_forwarding_retry);
    ui->spb_sequence_forwarding_interval->setValue(config.sendIntervalMs);
    ui->dsb_sequence_forwarding_yc_offset->setValue(config.ycValueOffset);
    ui->spb_sequence_forwarding_retry->setValue(config.retryCount);
}

void SequenceForwardingController::saveConfig()
{
    if (!DBManager::instance().isProjectOpen() || (m_engine && m_engine->isRunning()))
        return;
    DBManager::instance().saveSequenceForwardingConfig(DBManager::instance().currentProjectId(),
                                                       currentConfig());
}

QVector<SequenceForwardingItem> SequenceForwardingController::buildSnapshot(int pointType) const
{
    QVector<SequenceForwardingItem> snapshot;
    if (!DBManager::instance().isProjectOpen())
        return snapshot;

    QSet<int> selectedRcdIds;
    QTableWidget *table = tableForType(ui, pointType);
    for (int row = 0; row < table->rowCount(); ++row) {
        if (table->item(row, kColumnSelect)->checkState() == Qt::Checked
            && table->item(row, kColumnSelect)->data(kRoleExecutable).toBool()) {
            selectedRcdIds.insert(table->item(row, kColumnOrder)->data(Qt::UserRole).toInt());
        }
    }
    if (selectedRcdIds.isEmpty())
        return snapshot;

    const int projectId = DBManager::instance().currentProjectId();
    QHash<int, QVector<PointMappingRecord>> mappingsByRcdPointId;
    for (const auto &mapping : DBManager::instance().loadPointMappings(projectId)) {
        if (mapping.rcdPointId > 0)
            mappingsByRcdPointId[mapping.rcdPointId].append(mapping);
    }
    for (const auto &rcd : DBManager::instance().loadRcdPoints(projectId)) {
        if (rcd.pointType != pointType || !selectedRcdIds.contains(rcd.id))
            continue;
        const auto candidates = mappingsByRcdPointId.value(rcd.id);
        if (candidates.size() != 1)
            continue;
        const PointMappingRecord mapping = candidates.constFirst();
        if (mapping.id <= 0 || mapping.scdPointId <= 0 || mapping.scdReference.isEmpty()
            || mapping.scdPointType != rcd.pointType) {
            continue;
        }
        SequenceForwardingItem item;
        item.mappingId = mapping.id;
        item.rcdPointId = rcd.id;
        item.scdPointId = mapping.scdPointId;
        item.orderIndex = rcd.orderIndex;
        item.pointNo = rcd.pointNo;
        item.pointType = rcd.pointType;
        item.pointName = rcd.name;
        item.rcdReference = rcd.reference;
        item.scdReference = mapping.scdReference;
        item.iedName = mapping.iedName;
        snapshot.append(item);
    }
    return snapshot;
}

void SequenceForwardingController::startCurrentType(int pointType)
{
    if (!m_engine)
        return;
    // 同一 Eengine 同一时刻只能运行一个类型的任务；运行中直接拒绝并发启动。
    if (m_engine->isRunning()) {
        setStatusText(pointType, QStringLiteral("已有任务在运行，请先等待完成或停止。"));
        return;
    }
    auto snapshot = buildSnapshot(pointType);
    if (snapshot.isEmpty()) {
        setStatusText(pointType, QStringLiteral("没有选中的可执行点，无法开始转发。"));
        return;
    }
    const SequenceForwardingConfig config = currentConfig();
    if (!DBManager::instance().saveSequenceForwardingConfig(
            DBManager::instance().currentProjectId(), config)) {
        setStatusText(pointType, QStringLiteral("无法保存发送参数，未开始转发。"));
        return;
    }
    std::sort(snapshot.begin(), snapshot.end(), [](const SequenceForwardingItem &left,
                                                    const SequenceForwardingItem &right) {
        return left.orderIndex == right.orderIndex
            ? left.rcdPointId < right.rcdPointId : left.orderIndex < right.orderIndex;
    });
    QSet<int> allOrders;
    QTableWidget *table = tableForType(ui, pointType);
    for (int row = 0; row < table->rowCount(); ++row) {
        const int order = table->item(row, kColumnOrder)->text().toInt();
        if (order <= 0 || allOrders.contains(order)) {
            setStatusText(pointType, QStringLiteral("RCD 顺序存在缺失或重复，无法开始转发。"));
            return;
        }
        allOrders.insert(order);
    }
    if (!m_engine->canStart(snapshot, config)) {
        setStatusText(pointType, QStringLiteral("无法开始：IEC 61850 Server、客户端或任务快照未就绪。"));
        updateActionButtons();
        return;
    }
    // 在引擎排队调度前原子保存全量快照，停止后的未执行点也能进入报告。
    const int runId = DBManager::instance().beginSequenceForwardingRunWithSnapshot(
        DBManager::instance().currentProjectId(), pointType, snapshot, config,
        DBManager::instance().currentUsername());
    if (runId <= 0) {
        setStatusText(pointType, QStringLiteral("无法创建完整运行快照，未开始转发。"));
        return;
    }
    m_activeRunId = runId;
    m_activeProjectId = DBManager::instance().currentProjectId();
    m_activePointType = pointType;
    m_persistenceFailed = false;
    if (!m_engine->start(snapshot, config)) {
        DBManager::instance().finishSequenceForwardingRun(
            m_activeRunId, QStringLiteral("START_FAILED"), 0, 0, 0);
        m_activeRunId = 0;
        m_activeProjectId = 0;
        m_activePointType = PointType::Unknown;
        setStatusText(pointType, QStringLiteral("启动前链路状态发生变化，任务未执行。"));
    }
}

void SequenceForwardingController::updateActionButtons()
{
    const bool running = m_engine && m_engine->isRunning();
    const bool paused = m_engine && m_engine->isPaused();
    const bool ready = m_engine && m_engine->isLinkReady();
    const auto hasCheckedExecutable = [](QTableWidget *table) {
        for (int row = 0; row < table->rowCount(); ++row) {
            if (table->item(row, kColumnSelect)->checkState() == Qt::Checked
                && table->item(row, kColumnSelect)->data(kRoleExecutable).toBool()) {
                return true;
            }
        }
        return false;
    };
    ui->btn_sequence_forwarding_yx_start->setEnabled(!running && ready
        && hasCheckedExecutable(ui->tbw_sequence_forwarding_yx));
    ui->btn_sequence_forwarding_yc_start->setEnabled(!running && ready
        && hasCheckedExecutable(ui->tbw_sequence_forwarding_yc));
    const QString startTip = ready ? QString()
        : QStringLiteral("需先启动 IEC 61850 Server 并建立客户端连接");
    ui->btn_sequence_forwarding_yx_start->setToolTip(startTip);
    ui->btn_sequence_forwarding_yc_start->setToolTip(startTip);
    for (QPushButton *button : {ui->btn_sequence_forwarding_yx_pause,
                                ui->btn_sequence_forwarding_yc_pause}) {
        button->setEnabled(running);
        button->setText(paused ? QStringLiteral("继续") : QStringLiteral("暂停"));
    }
    ui->btn_sequence_forwarding_yx_stop->setEnabled(running);
    ui->btn_sequence_forwarding_yc_stop->setEnabled(running);
    for (QWidget *widget : {static_cast<QWidget *>(ui->spb_sequence_forwarding_interval),
                            static_cast<QWidget *>(ui->dsb_sequence_forwarding_yc_offset),
                            static_cast<QWidget *>(ui->spb_sequence_forwarding_retry)}) {
        widget->setEnabled(!running);
    }
}

void SequenceForwardingController::updateRowState(const SequenceForwardingResult &result)
{
    QTableWidget *table = tableForType(ui, result.item.pointType);
    for (int row = 0; row < table->rowCount(); ++row) {
        if (table->item(row, kColumnOrder)->data(Qt::UserRole).toInt()
            != result.item.rcdPointId) {
            continue;
        }
        table->item(row, kColumnExecutionStatus)->setText(
            result.status == QLatin1String("COMPLETED")
                ? QStringLiteral("已完成") : QStringLiteral("失败"));
        table->item(row, kColumnSentValue)->setText(result.sentValue);
        table->item(row, kColumnReason)->setText(result.reason);
        table->item(row, kColumnFinishedAt)->setText(
            result.finishedAt.toString(QStringLiteral("yyyy-MM-dd hh:mm:ss")));
        break;
    }
}

void SequenceForwardingController::persistResult(const SequenceForwardingResult &result)
{
    if (m_activeRunId <= 0 || m_activeProjectId <= 0)
        return;
    SequenceForwardingResultRecord record;
    record.runId = m_activeRunId;
    record.projectId = m_activeProjectId;
    record.queueIndex = result.queueIndex;
    record.mappingId = result.item.mappingId;
    record.rcdPointId = result.item.rcdPointId;
    record.scdPointId = result.item.scdPointId;
    record.orderIndex = result.item.orderIndex;
    record.pointNo = result.item.pointNo;
    record.pointType = result.item.pointType;
    record.pointName = result.item.pointName;
    record.rcdReference = result.item.rcdReference;
    record.scdReference = result.item.scdReference;
    record.iedName = result.item.iedName;
    record.status = result.status;
    record.sentValue = result.sentValue;
    record.reason = result.reason;
    record.finishedAt = result.finishedAt;
    if (!DBManager::instance().saveSequenceForwardingResult(record)) {
        m_persistenceFailed = true;
        setStatusText(result.item.pointType, QStringLiteral("逐点记录保存失败，正在停止任务。"));
        m_engine->stop();
    }
}

void SequenceForwardingController::persistAttempt(
    const SequenceForwardingAttemptRecord &attempt)
{
    if (m_activeRunId <= 0)
        return;
    SequenceForwardingAttemptRecord copy = attempt;
    copy.runId = m_activeRunId;
    if (!DBManager::instance().saveSequenceForwardingAttempt(copy)) {
        m_persistenceFailed = true;
        setStatusText(m_activePointType, QStringLiteral("尝试记录保存失败，正在停止任务。"));
        m_engine->stop();
    }
}

void SequenceForwardingController::finishActiveRun(int total, int completed, int succeeded, int failed,
                                                    SequenceForwardingFinishReason reason)
{
    if (m_activeRunId <= 0)
        return;
    const QString state = m_persistenceFailed ? QStringLiteral("PERSISTENCE_FAILED")
        : reason != SequenceForwardingFinishReason::Completed ? QStringLiteral("STOPPED")
        // 所有点都已调度不代表每个点都成功，运行摘要必须显式区分此情形。
        : failed > 0 ? QStringLiteral("COMPLETED_WITH_ERRORS")
                     : QStringLiteral("COMPLETED");
    const bool finished = DBManager::instance().finishSequenceForwardingRun(
        m_activeRunId, state, completed, succeeded, failed);
    if (!finished)
        setStatusText(m_activePointType, QStringLiteral("转发结束，但运行摘要保存失败。"));
    m_activeRunId = 0;
    m_activeProjectId = 0;
    m_activePointType = PointType::Unknown;
    Q_UNUSED(total)
    emit reportDataChanged();
}

void SequenceForwardingController::setStatusText(int pointType, const QString &text)
{
    statusForType(ui, pointType)->setText(text);
}
