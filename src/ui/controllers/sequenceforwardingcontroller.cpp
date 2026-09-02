#include "sequenceforwardingcontroller.h"
#include "sequenceforwardingtable.h"

#include "core/sequenceforwardingengine.h"
#include "core/sequenceforwarding.h"
#include "core/refmatcher.h"
#include "core/gatewaynetworkpolicy.h" // 通信控制点没有 SCD 叶子，需单独展示与准入。
#include "core/projectmanager.h"
#include "custom_widgets/filterheaderview.h"
#include "dbmanager.h"
#include "ui/simuuihelper.h"
#include "ui_mainwindow.h"

#include <QAction>
#include <QAbstractItemView>
#include <algorithm>
#include <QCheckBox>
#include <QColor>
#include <QComboBox>
#include <QDateTime>
#include <QDoubleSpinBox>
#include <QDoubleValidator>
#include <QHash>
#include <QHeaderView>
#include <QInputDialog>
#include <QPushButton>
#include <QSet>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QApplication>
#include <QMessageBox>
#include <QLineEdit>
#include <QMenu>
#include <QPalette>
#include <QRadioButton>
#include <QStyle>
#include <QTimer>

#include <qmath.h>

#include <memory>

namespace {

/// 返回主站点表导入时已写入 master_point_no 的类型偏移，供页面还原 Excel 原始点号。
int masterPointStoredOffset(int pointType, const PointTableImportConfig &config)
{
    if (pointType == PointType::YX)
        return config.yxOffset;
    if (pointType == PointType::YC)
        return config.ycOffset;
    return 0;
}

constexpr int kColumnSelect = 0;
// 主站点表信息列：只从主站 Excel 点表取点号/点名作参考展示，不参与执行判定。
constexpr int kColumnMasterPointNo = 1;
constexpr int kColumnMasterName = 2;
constexpr int kColumnPointNo = 3;
constexpr int kColumnName = 4;
constexpr int kColumnConfiguredValue = 5;
constexpr int kColumnRcdReference = 6;
constexpr int kColumnChildSignal = 7;
constexpr int kColumnScdReference = 8;
constexpr int kColumnIedName = 9;
constexpr int kColumnMappingStatus = 10;
constexpr int kColumnExecutionStatus = 11;
constexpr int kColumnSentValue = 12;
constexpr int kColumnReason = 13;
constexpr int kColumnFinishedAt = 14;
constexpr int kRoleExecutable = Qt::UserRole + 1;
constexpr int kRoleRcdPointId = Qt::UserRole + 2;
constexpr int kRoleChildReference = Qt::UserRole + 1; // 组合框选项内的原始引用，UserRole 仍是成员主键。
constexpr const char *kPropertyMergedChildSelectable = "sequenceMergedChildSelectable";
constexpr const char *kPropertyTaskInteractionLocked = "sequenceTaskInteractionLocked";
constexpr int kFullAutoResizeRowLimit = 500;

enum class StatusTone {
    Neutral,
    Success,
    Warning,
    Error,
    Progress
};

void setTextItem(QTableWidget *table, int row, int column, const QString &text)
{
    auto item = std::make_unique<QTableWidgetItem>(text);
    table->setItem(row, column, item.release());
}

/// 为关键状态列提供一致的颜色和标准图标，文本仍保留以便筛选、复制和导出核对。
void setStatusItem(QTableWidget *table, int row, int column, const QString &text,
                   StatusTone tone, const QString &toolTip = {})
{
    setTextItem(table, row, column, text);
    QTableWidgetItem *item = table->item(row, column);
    if (!item)
        return;

    QStyle::StandardPixmap icon = QStyle::SP_FileIcon;
    QColor color = QApplication::palette().color(QPalette::Text);
    switch (tone) {
    case StatusTone::Success:
        icon = QStyle::SP_DialogApplyButton;
        color = QColor(0, 128, 0);
        break;
    case StatusTone::Warning:
        icon = QStyle::SP_MessageBoxWarning;
        color = QColor(180, 110, 0);
        break;
    case StatusTone::Error:
        icon = QStyle::SP_MessageBoxCritical;
        color = QColor(190, 35, 35);
        break;
    case StatusTone::Progress:
        icon = QStyle::SP_BrowserReload;
        color = QColor(0, 90, 180);
        break;
    case StatusTone::Neutral:
        break;
    }
    item->setForeground(color);
    if (tone != StatusTone::Neutral)
        item->setIcon(QApplication::style()->standardIcon(icon));
    item->setToolTip(toolTip.isEmpty() ? text : toolTip);
}

/// 任务表不展示顺序列；行关联仍以 RCD 主键保存到选择项，避免依赖行号。
int rcdPointIdForRow(const QTableWidget *table, int row)
{
    const QTableWidgetItem *selectItem = table ? table->item(row, kColumnSelect) : nullptr;
    return selectItem ? selectItem->data(kRoleRcdPointId).toInt() : 0;
}

QTableWidget *tableForType(Ui::MainWindow *ui, int pointType)
{
    return pointType == PointType::YX
        ? ui->tbw_sequence_forwarding_yx : ui->tbw_sequence_forwarding_yc;
}

/// 使用与 MappingStore 一致的三级规则定位 SCD 点，避免页面与自动映射口径漂移。
const ScdPointRecord *findScdPoint(const QString &reference,
                                   const QHash<QString, ScdPointRecord> &scdByReference,
                                   bool allowStateLeafCompatibility = true)
{
    auto it = scdByReference.constFind(reference);
    if (it != scdByReference.constEnd())
        return &it.value();

    const QString normalized = RefMatcher::normalizeRcdRef(reference);
    if (normalized != reference) {
        it = scdByReference.constFind(normalized);
        if (it != scdByReference.constEnd())
            return &it.value();
    }

    const QString prefix = RefMatcher::extractLikePrefix(reference);
    if (!prefix.isEmpty()) {
        const ScdPointRecord *firstMatch = nullptr;
        for (auto point = scdByReference.constBegin(); point != scdByReference.constEnd(); ++point) {
            if (point.value().reference.startsWith(prefix)
                && (!firstMatch || point.value().id < firstMatch->id)) {
                // MappingStore 的 SCD 列表按 id 升序加载；前缀匹配保持同一确定性选择。
                firstMatch = &point.value();
            }
        }
        if (firstMatch)
            return firstMatch;
    }

    // 部分 RCD 使用 "$general"，而 SCD FCDA 默认以 "$stVal" 保存同一状态值。
    // 只替换最后一个叶子名，主路径（IED/LD/LN/FC/DO）仍必须按原规则匹配。
    if (allowStateLeafCompatibility) {
        const QString compatibleReference = RefMatcher::alternateStateLeafReference(reference);
        if (!compatibleReference.isEmpty())
            return findScdPoint(compatibleReference, scdByReference, false);
    }
    return nullptr;
}

struct ChildSignalPresentation {
    QString text;
    QString toolTip;
};

/// 展示 RCD 参与量自身的描述；SCD 只提供目标引用/IED 核对信息，不能充当名称来源。
ChildSignalPresentation childSignalPresentation(const RcdMergedMemberRecord &member,
                                                const ScdPointRecord *point)
{
    const QString reference = member.reference;
    const QString description = member.description.trimmed();
    const QString name = member.alias.trimmed();
    const QString text = !description.isEmpty() ? description.simplified()
        : !name.isEmpty() ? name.simplified()
        : !reference.isEmpty() ? reference : QStringLiteral("未配置引用");
    QStringList details;
    if (!description.isEmpty())
        details.append(QStringLiteral("RCD 描述：%1").arg(description));
    if (!name.isEmpty())
        details.append(QStringLiteral("RCD 别名：%1").arg(name));
    if (point && !point->iedName.isEmpty())
        details.append(QStringLiteral("IED：%1").arg(point->iedName));
    details.append(QStringLiteral("Reference：%1").arg(reference));
    if (point && point->reference != reference)
        details.append(QStringLiteral("匹配 Reference：%1").arg(point->reference));
    if (description.isEmpty())
        details.append(QStringLiteral("RCD 参与量未提供描述"));
    if (!point)
        details.append(QStringLiteral("未匹配 SCD 点"));
    return {text, details.join(QLatin1Char('\n'))};
}

/// 表格项用于名称筛选/复制；组合框显示同一文本，完整引用留在提示和数据角色中。
void syncChildSignalCell(QTableWidget *table, int row, QComboBox *combo)
{
    auto *cell = table->item(row, kColumnChildSignal);
    cell->setText(combo->currentText());
    cell->setData(Qt::UserRole, combo->currentData(kRoleChildReference));
    QString toolTip = combo->currentData(Qt::ToolTipRole).toString();
    if (!combo->property(kPropertyMergedChildSelectable).toBool())
        toolTip += QStringLiteral("\n原始 RCD Reference 已匹配 SCD，优先使用直连映射");
    cell->setToolTip(toolTip);
    combo->setToolTip(toolTip);
}

/// 仅当原始 RCD Reference 未命中 SCD 时，才使用合成信号选定的叶子子信号。
bool usesMergedChild(const RcdPointRecord &rcd,
                     const QHash<QString, ScdPointRecord> &scdByReference)
{
    return !rcd.selectedMergedReference.isEmpty()
        && findScdPoint(rcd.reference, scdByReference) == nullptr;
}

/// 合成信号在原始 DST/DTS 未命中时，以当前选中的叶子子信号替代该引用。
PointMappingRecord effectiveMapping(const RcdPointRecord &rcd,
                                    PointMappingRecord mapping,
                                    const QHash<QString, ScdPointRecord> &scdByReference)
{
    if (!usesMergedChild(rcd, scdByReference))
        return mapping;

    const ScdPointRecord *scd = findScdPoint(rcd.selectedMergedReference, scdByReference);
    if (!scd) {
        mapping.scdPointId = 0;
        mapping.scdReference.clear();
        mapping.scdPointType = PointType::Unknown;
        mapping.iedName.clear();
        return mapping;
    }

    mapping.scdPointId = scd->id;
    mapping.scdReference = scd->reference;
    mapping.scdPointType = scd->pointType;
    mapping.iedName = scd->iedName;
    return mapping;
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
    ui->cmb_sequence_forwarding_yx_bulk_value->clear();
    ui->cmb_sequence_forwarding_yx_bulk_value->addItem(QStringLiteral("批量设置值"));
    ui->cmb_sequence_forwarding_yx_bulk_value->addItem(QStringLiteral("分"), false);
    ui->cmb_sequence_forwarding_yx_bulk_value->addItem(QStringLiteral("合"), true);
    ui->le_sequence_forwarding_yc_bulk_value->setValidator(
        new QDoubleValidator(-1000000000.0, 1000000000.0, 3,
                             ui->le_sequence_forwarding_yc_bulk_value));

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
    connect(ui->chk_sequence_forwarding_yx_failures_only, &QCheckBox::toggled, this,
            [this](bool) { refilterTable(ui->tbw_sequence_forwarding_yx); });
    connect(ui->chk_sequence_forwarding_yc_failures_only, &QCheckBox::toggled, this,
            [this](bool) { refilterTable(ui->tbw_sequence_forwarding_yc); });
    connect(ui->btn_sequence_forwarding_yx_apply_bulk_value, &QPushButton::clicked, this,
            [this]() { applyManualValueToChecked(PointType::YX); });
    connect(ui->btn_sequence_forwarding_yc_apply_bulk_value, &QPushButton::clicked, this,
            [this]() { applyManualValueToChecked(PointType::YC); });
    connect(ui->spb_sequence_forwarding_interval,
            QOverload<int>::of(&QSpinBox::valueChanged), this,
            [this](int value) {
                const QSignalBlocker blocker(ui->spb_sequence_forwarding_yc_interval);
                ui->spb_sequence_forwarding_yc_interval->setValue(value);
                saveConfig();
            });
    connect(ui->dsb_sequence_forwarding_yc_offset,
            QOverload<double>::of(&QDoubleSpinBox::valueChanged), this,
            [this](double value) {
                saveConfig();
                // 共享参数改变后立即重算手动值，避免首发值和后续步进使用不同偏移量。
                resetManualYcValues(value);
            });
    connect(ui->spb_sequence_forwarding_retry,
            QOverload<int>::of(&QSpinBox::valueChanged), this,
            [this](int value) {
                const QSignalBlocker blocker(ui->spb_sequence_forwarding_yc_retry);
                ui->spb_sequence_forwarding_yc_retry->setValue(value);
                saveConfig();
            });
    connect(ui->spb_sequence_forwarding_yc_interval,
            QOverload<int>::of(&QSpinBox::valueChanged), this,
            [this](int value) {
                const QSignalBlocker blocker(ui->spb_sequence_forwarding_interval);
                ui->spb_sequence_forwarding_interval->setValue(value);
                saveConfig();
            });
    connect(ui->spb_sequence_forwarding_yc_retry,
            QOverload<int>::of(&QSpinBox::valueChanged), this,
            [this](int value) {
                const QSignalBlocker blocker(ui->spb_sequence_forwarding_retry);
                ui->spb_sequence_forwarding_retry->setValue(value);
                saveConfig();
            });
    const auto transferModeChanged = [this](bool checked) {
        if (!checked)
            return;
        // 转发方式是页面级配置，切换一次必须同时刷新两类任务的控件和执行规则。
        applyTransferMode(PointType::YX);
        applyTransferMode(PointType::YC);
        saveConfig();
        updateActionButtons();
    };
    connect(ui->rdo_sequence_forwarding_manual, &QRadioButton::toggled, this,
            transferModeChanged);
    connect(ui->rdo_sequence_forwarding_automatic, &QRadioButton::toggled, this,
            transferModeChanged);

    if (m_engine) {
        connect(m_engine, &SequenceForwardingEngine::pointDispatching, this,
                [this](int queueIndex, const SequenceForwardingItem &) {
            if (!DBManager::instance().markSequenceForwardingPointStarted(m_activeRunId, queueIndex)) {
                m_persistenceFailed = true;
                m_engine->stop(); // 写前标记失败，禁止向协议线程派发。
            }
        });
        connect(m_engine, &SequenceForwardingEngine::pointStarted, this,
                [this](int index, int total, const SequenceForwardingItem &item) {
                    QTableWidget *table = tableForType(ui, item.pointType);
                    for (int row = 0; row < table->rowCount(); ++row) {
                        if (rcdPointIdForRow(table, row) == item.rcdPointId) {
                            setStatusItem(table, row, kColumnExecutionStatus,
                                          QStringLiteral("执行中（%1/%2）").arg(index).arg(total),
                                          StatusTone::Progress);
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
                    persistResult(result);
                    if (!m_persistenceFailed)
                        updateRowState(result);
                    advanceSingleManualYcValue(result);
                    syncFailedSingleYxValue(result);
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
                    m_advancingManualYcPointId = 0;
                    updateActionButtons();
                });
        connect(m_engine, &SequenceForwardingEngine::readinessChanged,
                this, [this](bool) { updateActionButtons(); });
        connect(m_engine, &SequenceForwardingEngine::stateChanged,
                this, [this](const QString &) { updateActionButtons(); });
    }
    applyTransferMode(PointType::YX);
    applyTransferMode(PointType::YC);
    reset();
}

void SequenceForwardingController::reloadTaskTables()
{
    // 运行队列已是不可变快照；运行中重载页面会掩盖实时状态，留待任务结束后刷新。
    if (m_engine && m_engine->isRunning())
        return;
    const int projectId = DBManager::instance().isProjectOpen()
        ? DBManager::instance().currentProjectId() : 0;
    if (m_manualValuesProjectId != projectId) {
        m_manualValues.clear();
        m_manualValuesProjectId = projectId;
    }
    loadConfig();
    reloadTaskTable(ui->tbw_sequence_forwarding_yx, PointType::YX);
    reloadTaskTable(ui->tbw_sequence_forwarding_yc, PointType::YC);
    m_loadedProjectId = projectId;
    m_taskTablesLoaded = projectId > 0;
    updateActionButtons();
}

void SequenceForwardingController::ensureTaskTablesLoaded()
{
    if (!DBManager::instance().isProjectOpen())
        return;

    const int projectId = DBManager::instance().currentProjectId();
    if (m_taskTablesLoaded && m_loadedProjectId == projectId) {
        // 仅同步按钮可用性，页面切换不能重复执行大表重建。
        updateActionButtons();
        return;
    }
    reloadTaskTables();
}

void SequenceForwardingController::reset()
{
    if (m_engine && m_engine->isRunning()) {
        m_resetPending = true;
        m_engine->stop();
        return; // 在途写入尚未结算时保留 runId 和数据库生命周期。
    }
    m_resetPending = false;
    ui->tbw_sequence_forwarding_yx->setRowCount(0);
    ui->tbw_sequence_forwarding_yc->setRowCount(0);
    setTaskStatistics(PointType::YX, 0, 0, 0);
    setTaskStatistics(PointType::YC, 0, 0, 0);
    setRunStatistics(PointType::YX, 0, 0);
    setRunStatistics(PointType::YC, 0, 0);
    ui->chk_sequence_forwarding_yx_failures_only->setChecked(false);
    ui->chk_sequence_forwarding_yc_failures_only->setChecked(false);
    m_activeRunId = 0;
    m_activeProjectId = 0;
    m_activePointType = PointType::Unknown;
    m_persistenceFailed = false;
    m_manualValues.clear();
    m_manualValuesProjectId = 0;
    m_advancingManualYcPointId = 0;
    m_loadedProjectId = 0;
    m_taskTablesLoaded = false;
    m_taskRcdPoints.clear();
    m_taskMappings.clear();
    m_taskScdByReference.clear();
    m_taskMergedMembers.clear();
    updateActionButtons();
}

void SequenceForwardingController::setupTable(QTableWidget *table)
{
    table->setColumnCount(15);
    table->setHorizontalHeaderLabels({
        QStringLiteral("选择"), QStringLiteral("主站点号"), QStringLiteral("主站点名"),
        QStringLiteral("RCD点号"), QStringLiteral("RCD点名"),
        QStringLiteral("设置值"), QStringLiteral("RCD Reference"),
        QStringLiteral("子信号"), QStringLiteral("61850 Reference"),
        QStringLiteral("IED"), QStringLiteral("映射状态"),
        QStringLiteral("本地模型状态"), QStringLiteral("发送值"), QStringLiteral("原因"),
        QStringLiteral("完成时间")});
    table->setToolTip(QStringLiteral("“本地模型状态”仅表示本工具更新 IEC 61850 Server 模型的结果；"
                                     "Report 提交和对端处理状态请在 61850 Client 会话页查看。"));
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setContextMenuPolicy(Qt::CustomContextMenu);
    table->setAlternatingRowColors(true);
    table->setSortingEnabled(false);
    table->verticalHeader()->setVisible(false);
    table->horizontalHeader()->setStretchLastSection(true);
    connect(table, &QTableWidget::customContextMenuRequested, this,
            [this, table](const QPoint &position) {
        const int pointType = table == ui->tbw_sequence_forwarding_yx
            ? PointType::YX : PointType::YC;
        showTaskContextMenu(table, pointType, position);
    });
    connect(table, &QTableWidget::cellDoubleClicked, this,
            [this, table](int row, int column) {
        // 主站点名是操作者识别目标的入口；其他列双击只保留原有查看行为，避免误发。
        if (column != kColumnMasterName)
            return;
        const int pointType = table == ui->tbw_sequence_forwarding_yx
            ? PointType::YX : PointType::YC;
        // 遥信双击是一次明确的人工变位，不受页面当前自动/手动方式影响。
        startSinglePoint(table, pointType, row, pointType == PointType::YX);
    });
}

void SequenceForwardingController::setupFilterHeader(QTableWidget *table)
{
    auto *filterHeader = new FilterHeaderView(Qt::Horizontal, table);
    table->setHorizontalHeader(filterHeader);
    filterHeader->setSortIndicatorShown(false);
    connect(filterHeader, &FilterHeaderView::filterTextChanged, this,
            [this, table](int column, const QString &text) {
        if (m_engine && m_engine->isRunning())
            return;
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
    // 运行期间任务集合已创建为 Engine 快照，筛选变化不应改变操作者对当前任务的认知。
    if (m_engine && m_engine->isRunning())
        return;

    for (int row = 0; row < table->rowCount(); ++row)
        refilterRow(table, row);
}

void SequenceForwardingController::refilterRow(QTableWidget *table, int row)
{
    const auto filters = m_columnFilters.value(table);
    bool visible = true;
    for (auto it = filters.cbegin(); visible && it != filters.cend(); ++it) {
        const auto *item = table->item(row, it.key());
        visible = item && item->text().contains(it.value(), Qt::CaseInsensitive);
    }
    const bool failuresOnly = table == ui->tbw_sequence_forwarding_yx
        ? ui->chk_sequence_forwarding_yx_failures_only->isChecked()
        : ui->chk_sequence_forwarding_yc_failures_only->isChecked();
    if (visible && failuresOnly) {
        const auto *status = table->item(row, kColumnExecutionStatus);
        visible = status && QStringList{QStringLiteral("失败"), QStringLiteral("部分完成"),
                                        QStringLiteral("结果未知")}.contains(status->text());
    }
    if (table->isRowHidden(row) == visible)
        table->setRowHidden(row, !visible);
}

void SequenceForwardingController::showTaskContextMenu(QTableWidget *table, int pointType,
                                                        const QPoint &position)
{
    if (!table)
        return;

    const bool running = m_engine && m_engine->isRunning();
    QMenu menu(table);
    QAction *selectAllAction = menu.addAction(QStringLiteral("全选可执行点"));
    QAction *clearAllAction = menu.addAction(QStringLiteral("全不选"));
    selectAllAction->setEnabled(!running);
    clearAllAction->setEnabled(!running);
    connect(selectAllAction, &QAction::triggered, this,
            [this, table]() { setAllExecutableSelected(table, true); });
    connect(clearAllAction, &QAction::triggered, this,
            [this, table]() { setAllExecutableSelected(table, false); });

    const QTableWidgetItem *clickedItem = table->itemAt(position);
    const int row = clickedItem ? clickedItem->row() : -1;
    const QTableWidgetItem *selectItem = row >= 0 ? table->item(row, kColumnSelect) : nullptr;
    if (selectItem && selectItem->data(kRoleExecutable).toBool()) {
        menu.addSeparator();
        QAction *forwardAction = menu.addAction(QStringLiteral("按设置值转发此点"));
        bool manualValueValid = true;
        if (isManualTransferMode()) {
            const QVariant value = manualValueForRow(table, row, pointType);
            bool yxValue = false;
            double ycValue = 0.0;
            manualValueValid = pointType == PointType::YX
                ? SequenceForwardingPolicy::manualYxValue(value, yxValue)
                : SequenceForwardingPolicy::manualYcValue(value, ycValue);
        }
        const bool gatewayAction = gatewayNetworkTarget(
            table->item(row, kColumnRcdReference)->text()).isValid();
        const bool channelReady = isSinglePointChannelReady(table, row);
        // 缺少手动值时仍允许进入单点转发，由统一入口弹窗补值。
        forwardAction->setEnabled(!running && channelReady);
        if (!channelReady) {
            forwardAction->setToolTip(
                gatewayAction ? QStringLiteral("请先启动 IEC 61850 服务")
                              : QStringLiteral("请先启动 IEC 61850 服务，并确保目标 IED 已连接且点位可用"));
        } else if (!manualValueValid) {
            forwardAction->setToolTip(pointType == PointType::YX
                ? QStringLiteral("点击后选择本次转发的分或合")
                : QStringLiteral("点击后输入本次转发的遥测值"));
        }
        connect(forwardAction, &QAction::triggered, this,
                [this, table, pointType, row]() { startSinglePoint(table, pointType, row); });
    }
    menu.exec(table->viewport()->mapToGlobal(position));
}

void SequenceForwardingController::setAllExecutableSelected(QTableWidget *table, bool selected)
{
    if (!table || (m_engine && m_engine->isRunning()))
        return;

    const QSignalBlocker blocker(table);
    for (int row = 0; row < table->rowCount(); ++row) {
        QTableWidgetItem *selectItem = table->item(row, kColumnSelect);
        if (selectItem && selectItem->data(kRoleExecutable).toBool())
            selectItem->setCheckState(selected ? Qt::Checked : Qt::Unchecked);
    }
    updateActionButtons();
}

void SequenceForwardingController::applyManualValueToChecked(int pointType)
{
    if (!isManualTransferMode() || (m_engine && m_engine->isRunning()))
        return;

    QTableWidget *table = tableForType(ui, pointType);
    QVariant value;
    QString valueName;
    if (pointType == PointType::YX) {
        value = ui->cmb_sequence_forwarding_yx_bulk_value->currentData();
        valueName = ui->cmb_sequence_forwarding_yx_bulk_value->currentText();
    } else {
        const QString text = ui->le_sequence_forwarding_yc_bulk_value->text().trimmed();
        bool ok = false;
        const double number = text.toDouble(&ok);
        if (ok && !qIsNaN(number) && !qIsInf(number))
            value = number;
        valueName = text;
    }

    bool yxValue = false;
    double ycValue = 0.0;
    const bool valueValid = pointType == PointType::YX
        ? SequenceForwardingPolicy::manualYxValue(value, yxValue)
        : SequenceForwardingPolicy::manualYcValue(value, ycValue);
    if (!valueValid) {
        QMessageBox::information(QApplication::activeWindow(), QStringLiteral("批量设置值"),
                                 pointType == PointType::YX
                                     ? QStringLiteral("请选择“分”或“合”。")
                                     : QStringLiteral("请输入有效的遥测数值。"));
        return;
    }

    int affectedCount = 0;
    for (int row = 0; row < table->rowCount(); ++row) {
        const QTableWidgetItem *selectItem = table->item(row, kColumnSelect);
        if (selectItem && selectItem->data(kRoleExecutable).toBool()
            && selectItem->checkState() == Qt::Checked) {
            ++affectedCount;
        }
    }
    if (affectedCount == 0) {
        QMessageBox::information(QApplication::activeWindow(), QStringLiteral("批量设置值"),
                                 QStringLiteral("没有已勾选的可执行点。"));
        return;
    }

    const auto answer = QMessageBox::question(
        QApplication::activeWindow(), QStringLiteral("确认批量设置"),
        QStringLiteral("将“%1”应用到 %2 个已勾选的可执行点？\n已有逐点设置值将被覆盖。")
            .arg(valueName).arg(affectedCount));
    if (answer != QMessageBox::Yes)
        return;

    for (int row = 0; row < table->rowCount(); ++row) {
        QTableWidgetItem *selectItem = table->item(row, kColumnSelect);
        if (!selectItem || !selectItem->data(kRoleExecutable).toBool()
            || selectItem->checkState() != Qt::Checked) {
            continue;
        }
        const int rcdPointId = rcdPointIdForRow(table, row);
        if (rcdPointId <= 0)
            continue;
        m_manualValues.insert(rcdPointId, value);
        if (pointType == PointType::YX) {
            auto *editor = qobject_cast<QComboBox *>(
                table->cellWidget(row, kColumnConfiguredValue));
            if (editor) {
                const QSignalBlocker blocker(editor);
                editor->setCurrentIndex(yxValue ? 2 : 1);
            }
        } else {
            auto *editor = qobject_cast<QLineEdit *>(
                table->cellWidget(row, kColumnConfiguredValue));
            if (editor) {
                const QSignalBlocker blocker(editor);
                editor->setText(SequenceForwardingPolicy::formatYcValue(ycValue));
            }
        }
        if (QTableWidgetItem *display = table->item(row, kColumnConfiguredValue))
            display->setText(pointType == PointType::YX ? valueName
                                                         : SequenceForwardingPolicy::formatYcValue(ycValue));
    }
    updateActionButtons();
}

void SequenceForwardingController::setTaskTableInteractionLocked(QTableWidget *table, bool locked)
{
    if (!table)
        return;

    const QVariant previousState = table->property(kPropertyTaskInteractionLocked);
    if (previousState.isValid() && previousState.toBool() == locked)
        return;

    // 修改 Item flags 也会触发 itemChanged；屏蔽它，避免状态刷新递归进入本函数。
    const QSignalBlocker blocker(table);
    table->setProperty(kPropertyTaskInteractionLocked, locked);
    table->setSelectionMode(locked ? QAbstractItemView::NoSelection
                                   : QAbstractItemView::ExtendedSelection);
    if (QHeaderView *header = table->horizontalHeader())
        header->setEnabled(!locked);

    for (int row = 0; row < table->rowCount(); ++row) {
        QTableWidgetItem *selectItem = table->item(row, kColumnSelect);
        if (selectItem) {
            const bool executable = selectItem->data(kRoleExecutable).toBool();
            selectItem->setFlags(locked || !executable
                ? Qt::NoItemFlags
                : Qt::ItemIsEnabled | Qt::ItemIsUserCheckable);
        }
        if (auto *childSignalCombo = qobject_cast<QComboBox *>(
                table->cellWidget(row, kColumnChildSignal))) {
            const bool selectable = childSignalCombo
                ->property(kPropertyMergedChildSelectable).toBool();
            childSignalCombo->setEnabled(!locked && selectable);
        }
    }
}

void SequenceForwardingController::reloadTaskTable(QTableWidget *table, int pointType)
{
    // 运行中的 Engine 只消费已固定的快照，不能用数据库重载替换正在展示的任务。
    if (m_engine && m_engine->isRunning())
        return;

    // 重建后是新编辑器，即使模式相同也需要应用一次使能状态。
    m_appliedTransferModes.remove(pointType);
    captureManualValues(table, pointType);
    // 只在同工程刷新时复用选择；按 RCD 主键保留，不能依赖变化后的行号。
    const int currentProjectId = DBManager::instance().isProjectOpen()
        ? DBManager::instance().currentProjectId() : 0;
    const bool firstLoad = !m_taskTablesLoaded || m_loadedProjectId != currentProjectId;
    QHash<int, bool> previousSelection;
    if (!firstLoad) {
        for (int row = 0; row < table->rowCount(); ++row) {
            const auto *selection = table->item(row, kColumnSelect);
            const int rcdPointId = rcdPointIdForRow(table, row);
            if (selection && rcdPointId > 0)
                previousSelection.insert(rcdPointId,
                                         selection->checkState() == Qt::Checked);
        }
    }
    const bool updatesEnabled = table->updatesEnabled();
    QCheckBox *failuresOnly = pointType == PointType::YX
        ? ui->chk_sequence_forwarding_yx_failures_only
        : ui->chk_sequence_forwarding_yc_failures_only;
    const QSignalBlocker failuresOnlyBlocker(failuresOnly);
    failuresOnly->setChecked(false);
    setRunStatistics(pointType, 0, 0);
    table->setUpdatesEnabled(false);
    table->blockSignals(true);
    table->setRowCount(0);

    if (!DBManager::instance().isProjectOpen()) {
        setStatusText(pointType, QStringLiteral("未打开工程。"));
        setTaskStatistics(pointType, 0, 0, 0);
        table->blockSignals(false);
        table->setUpdatesEnabled(updatesEnabled);
        return;
    }

    const int projectId = DBManager::instance().currentProjectId();
    const auto rcdPoints = DBManager::instance().loadRcdPoints(projectId);
    const auto masterPoints = DBManager::instance().loadMasterPoints(projectId);
    const auto importConfig = DBManager::instance().loadPointTableImportConfig(
        projectId, ProjectManager::FT_POINT);
    const int masterPointOffset = masterPointStoredOffset(pointType, importConfig);
    const auto mappings = DBManager::instance().loadPointMappings(projectId);
    const auto scdPoints = DBManager::instance().loadScdPoints(projectId);
    QHash<QString, ScdPointRecord> scdByReference;
    for (const auto &scd : scdPoints)
        scdByReference.insert(scd.reference, scd);
    const auto mergedMembers = DBManager::instance().loadRcdMergedMembers(projectId);
    QHash<int, QVector<RcdMergedMemberRecord>> membersByRcdPointId;
    for (const auto &member : mergedMembers)
        membersByRcdPointId[member.rcdPointId].append(member);
    QHash<int, QVector<PointMappingRecord>> mappingsByRcdPointId;
    for (const auto &mapping : mappings) {
        if (mapping.rcdPointId > 0)
            mappingsByRcdPointId[mapping.rcdPointId].append(mapping);
    }
    QHash<int, RcdPointRecord> rcdById;
    for (const auto &rcd : rcdPoints)
        rcdById.insert(rcd.id, rcd);
    m_taskRcdPoints = rcdById;
    m_taskMappings = mappingsByRcdPointId;
    m_taskScdByReference = scdByReference;
    m_taskMergedMembers = membersByRcdPointId;
    QHash<int, MasterPointRecord> masterById;
    for (const auto &mp : masterPoints)
        masterById.insert(mp.id, mp);

    // 任务表以主站点表为行基准：当前类型的全部主站点都显示，第 1/2 列
    // 固定是主站点点号/点名，仅作参考；行建造规则下沉至 Policy 纯函数。
    const auto rowSpecs = SequenceForwardingPolicy::buildTaskRows(
        pointType, rcdPoints, masterPoints, mappings);

    // 一次分配行数；逐行 insertRow 会反复对已有的全部 cellWidget 做几何布局。
    table->setRowCount(rowSpecs.size());
    int nextRow = 0;

    int executableCount = 0;
    int unmappedCount = 0;
    // SCD 匹配按引用复用，但 RCD 描述按成员保留，同一引用的别名/描述可能不同。
    QHash<QString, const ScdPointRecord *> childTargets;
    for (const auto &spec : rowSpecs) {
        const bool hasMaster = spec.masterPointId > 0;
        const bool hasRcd = spec.rcdPointId > 0;
        const RcdPointRecord rcd = hasRcd ? rcdById.value(spec.rcdPointId)
                                          : RcdPointRecord();
        const MasterPointRecord master = hasMaster ? masterById.value(spec.masterPointId)
                                                   : MasterPointRecord();
        const GatewayNetworkTarget gatewayTarget = gatewayNetworkTarget(rcd.reference);

        PointMappingRecord mapping;
        QString code;
        QString executionState = QStringLiteral("不可执行");
        bool executable = false;
        bool mergedChildInUse = false;
        if (hasRcd) {
            const auto candidates = mappingsByRcdPointId.value(rcd.id);
            mapping = candidates.value(0);
            if (candidates.size() > 1)
                mapping.mappingStatus = QStringLiteral("CONFLICT");
            mergedChildInUse = usesMergedChild(rcd, scdByReference);
            mapping = effectiveMapping(rcd, mapping, scdByReference);
            // 可执行性判定下沉至 Policy 纯函数，返回稳定原因代码（需求 7 节）。
            code = SequenceForwardingPolicy::executabilityCode(pointType, rcd, mapping);
            executionState = code.isEmpty() ? QStringLiteral("可执行")
                                            : QStringLiteral("不可执行");
            executable = code.isEmpty();
            if (!executable) {
                if (code == QStringLiteral("UNMAPPED"))
                    ++unmappedCount;
            } else {
                ++executableCount;
            }
        } else {
            // 主站多出的点没有 RCD，仅作参考，明确提示不可执行。
            code = QStringLiteral("无对应RCD点");
        }

        const int row = nextRow++;
        auto selectItem = std::make_unique<QTableWidgetItem>();
        selectItem->setFlags(executable
            ? Qt::ItemIsEnabled | Qt::ItemIsUserCheckable : Qt::NoItemFlags);
        selectItem->setCheckState(SequenceForwardingPolicy::restoredSelection(
            rcd.id, executable, previousSelection, firstLoad) ? Qt::Checked : Qt::Unchecked);
        // 执行状态会在运行后改写；可执行资格单独保存，保证完成后可再次发起新一轮任务。
        selectItem->setData(kRoleExecutable, executable);
        selectItem->setData(kRoleRcdPointId, spec.rcdPointId);
        table->setItem(row, kColumnSelect, selectItem.release());
        // 主站点表信息只作参考展示；数据库点号已在导入时叠加本类型偏移，页面将其扣除，
        // 不回写 master_point，也不改变仍以 RCD 为准的转发逻辑。
        setTextItem(table, row, kColumnMasterPointNo,
                    hasMaster ? QString::number(qint64(master.masterPointNo)
                                                  - qint64(masterPointOffset))
                              : QStringLiteral("—"));
        setTextItem(table, row, kColumnMasterName,
                    hasMaster ? master.name : QStringLiteral("—"));
        if (executable) {
            table->item(row, kColumnMasterName)->setToolTip(
                pointType == PointType::YX
                    ? QStringLiteral("双击读取当前 IEC 61850 模型值并发送反值。")
                    : QStringLiteral("双击发送当前值；成功后自动增加当前遥测偏移量。"));
        }
        setTextItem(table, row, kColumnPointNo,
                    hasRcd ? QString::number(rcd.pointNo) : QStringLiteral("—"));
        setTextItem(table, row, kColumnName,
                    hasRcd ? rcd.name : QStringLiteral("—"));
        if (hasRcd)
            createManualValueEditor(table, row, pointType, rcd.id, rcd.pointNo);
        else
            setTextItem(table, row, kColumnConfiguredValue, QStringLiteral("—"));
        setTextItem(table, row, kColumnRcdReference,
                    hasRcd ? rcd.reference : QStringLiteral("—"));
        const auto memberCandidates = membersByRcdPointId.value(rcd.id);
        if (!hasRcd || memberCandidates.isEmpty()) {
            setTextItem(table, row, kColumnChildSignal, QStringLiteral("—"));
        } else {
            setTextItem(table, row, kColumnChildSignal, {});
            auto ownedCombo = std::make_unique<QComboBox>(table);
            auto *childSignalCombo = ownedCombo.get();
            QHash<QString, int> labelCounts;
            QVector<ChildSignalPresentation> presentations;
            for (const auto &member : memberCandidates) {
                if (!childTargets.contains(member.reference))
                    childTargets.insert(member.reference, findScdPoint(member.reference, scdByReference));
                const auto presentation = childSignalPresentation(member, childTargets.value(member.reference));
                ++labelCounts[presentation.text];
                presentations.append(presentation);
            }
            int selectedIndex = 0;
            for (int index = 0; index < memberCandidates.size(); ++index) {
                const auto &member = memberCandidates.at(index);
                const auto &presentation = presentations.at(index);
                // 同名叶子必须仍可区分，避免把显示名当成唯一身份选错转发目标。
                const QString label = labelCounts.value(presentation.text) > 1
                    ? QStringLiteral("%1 [%2]").arg(presentation.text, member.reference)
                    : presentation.text;
                childSignalCombo->addItem(label, member.id);
                childSignalCombo->setItemData(index, presentation.toolTip, Qt::ToolTipRole);
                childSignalCombo->setItemData(index, member.reference, kRoleChildReference);
                if (member.selected)
                    selectedIndex = index;
            }
            childSignalCombo->setCurrentIndex(selectedIndex);
            // 原始 Reference 直连 SCD 时优先使用它；仍展示叶子信息供核对，
            // 但不允许选择一个不会参与执行的子信号。
            childSignalCombo->setProperty(kPropertyMergedChildSelectable, mergedChildInUse);
            childSignalCombo->setEnabled(mergedChildInUse);
            syncChildSignalCell(table, row, childSignalCombo);
            table->setCellWidget(row, kColumnChildSignal, ownedCombo.release());
            // 只响应用户确认；初始化或程序化索引同步不能启动保存/重建任务。
            connect(childSignalCombo, QOverload<int>::of(&QComboBox::activated), this,
                    [this, table, pointType, projectId, rcdPointId = rcd.id,
                     childSignalCombo](int index) {
                selectMergedChild(table, pointType, projectId, rcdPointId, childSignalCombo, index);
            });
        }
        setTextItem(table, row, kColumnScdReference,
                    !hasRcd ? QStringLiteral("—")
                    : gatewayTarget.isValid() ? rcd.reference : mapping.scdReference);
        // 显示映射目标 IED，方便操作人员确认逐点转发的目标设备。
        setTextItem(table, row, kColumnIedName,
                    !hasRcd ? QStringLiteral("—")
                    : gatewayTarget.isValid() ? gatewayTarget.iedName : mapping.iedName);
        QString mappingStatus;
        StatusTone mappingTone = StatusTone::Neutral;
        if (hasRcd) {
            mappingStatus = mappingsByRcdPointId.value(rcd.id).size() > 1
                ? QStringLiteral("映射冲突")
                : gatewayTarget.isValid()
                    ? QStringLiteral("IED %1网通信控制").arg(gatewayTarget.networkLeg)
                : mergedChildInUse && mapping.scdPointId > 0
                    ? QStringLiteral("合成信号→子信号")
                : mergedChildInUse
                    ? QStringLiteral("子信号未匹配 SCD")
                : mapping.id > 0 && mapping.scdPointId > 0
                    ? QStringLiteral("RCD→SCD 已关联")
                    : QStringLiteral("未建立映射");
            mappingTone = mappingsByRcdPointId.value(rcd.id).size() > 1
                ? StatusTone::Error
                : gatewayTarget.isValid()
                ? StatusTone::Warning
                : mappingStatus == QStringLiteral("RCD→SCD 已关联")
                ? StatusTone::Success
                : mappingStatus == QStringLiteral("合成信号→子信号")
                    ? StatusTone::Warning : StatusTone::Error;
        } else {
            mappingStatus = QStringLiteral("—");
        }
        setStatusItem(table, row, kColumnMappingStatus, mappingStatus, mappingTone);
        setStatusItem(table, row, kColumnExecutionStatus, executionState,
                      executable ? StatusTone::Success : StatusTone::Error,
                      executable ? QStringLiteral("已满足转发前置条件") : code);
        setTextItem(table, row, kColumnSentValue, {});
        setTextItem(table, row, kColumnReason, code);
        setTextItem(table, row, kColumnFinishedAt, {});

        // Engine 按选择项内的稳定 RCD 主键创建快照，不依赖当前行号或显示排序。
        table->item(row, kColumnScdReference)->setData(Qt::UserRole,
                                                       hasRcd ? mapping.id : 0);
    }

    const QString typeName = pointType == PointType::YX
        ? QStringLiteral("遥信") : QStringLiteral("遥测");
    // resizeColumnsToContents 会遍历每个单元格；数千点时会明显阻塞 UI。
    if (table->rowCount() <= kFullAutoResizeRowLimit) {
        resizeTableColumnsToContents(table);
    } else {
        const QVector<int> widths{50, 90, 160, 75, 150, 95, 220, 180,
                                  250, 120, 140, 120, 100, 180, 150};
        for (int column = 0; column < widths.size(); ++column)
            table->setColumnWidth(column, widths.at(column));
    }
    table->horizontalHeader()->setStretchLastSection(true);
    refilterTable(table);
    setStatusText(pointType, QStringLiteral("就绪：已加载%1顺序任务。").arg(typeName));
    setTaskStatistics(pointType, table->rowCount(), executableCount, unmappedCount);
    table->blockSignals(false);
    applyTransferMode(pointType);
    setTaskTableInteractionLocked(table, false);
    table->setUpdatesEnabled(updatesEnabled);
}

void SequenceForwardingController::selectMergedChild(QTableWidget *table, int pointType,
    int projectId, int rcdPointId, QComboBox *combo, int index)
{
    auto &db = DBManager::instance();
    if (!combo || index < 0 || !combo->property(kPropertyMergedChildSelectable).toBool()
        || !m_taskTablesLoaded || m_loadedProjectId != projectId
        || !db.isProjectOpen() || db.currentProjectId() != projectId
        || (m_engine && m_engine->isRunning()) || !m_taskRcdPoints.contains(rcdPointId))
        return;

    auto &members = m_taskMergedMembers[rcdPointId];
    const int memberId = combo->itemData(index).toInt();
    int previousMemberId = 0;
    QString reference;
    for (const auto &member : members) {
        if (member.selected)
            previousMemberId = member.id;
        if (member.id == memberId)
            reference = member.reference;
    }
    if (previousMemberId == memberId)
        return;
    if (reference.isEmpty() || !db.selectRcdMergedMember(projectId, rcdPointId, memberId)) {
        // 保存失败时回退编辑器；不能让显示目标和实际执行时读取的数据库不一致。
        const QSignalBlocker blocker(combo);
        combo->setCurrentIndex(combo->findData(previousMemberId));
        setStatusText(pointType, QStringLiteral("子信号保存失败，已保留原选择，请检查工程数据库。"));
        return;
    }
    for (auto &member : members)
        member.selected = member.id == memberId;
    auto &rcd = m_taskRcdPoints[rcdPointId];
    rcd.selectedMergedReference = reference;
    const auto candidates = m_taskMappings.value(rcdPointId);
    auto mapping = candidates.value(0);
    if (candidates.size() > 1)
        mapping.mappingStatus = QStringLiteral("CONFLICT");
    mapping = effectiveMapping(rcd, mapping, m_taskScdByReference);
    const QString code = SequenceForwardingPolicy::executabilityCode(pointType, rcd, mapping);
    const bool executable = code.isEmpty();
    const QString mappingStatus = candidates.size() > 1 ? QStringLiteral("映射冲突")
        : mapping.scdPointId > 0 ? QStringLiteral("合成信号→子信号")
                                : QStringLiteral("子信号未匹配 SCD");

    int executableCount = 0, unmappedCount = 0;
    bool removedSuccess = false, removedFailure = false;
    {
        const QSignalBlocker blocker(table);
        for (int row = 0; row < table->rowCount(); ++row) {
            auto *selection = table->item(row, kColumnSelect);
            if (rcdPointIdForRow(table, row) == rcdPointId) {
                const QString oldStatus = table->item(row, kColumnExecutionStatus)->text();
                removedSuccess |= oldStatus == QStringLiteral("已完成");
                removedFailure |= QStringList{QStringLiteral("失败"), QStringLiteral("部分完成"),
                                               QStringLiteral("结果未知")}.contains(oldStatus);
                selection->setData(kRoleExecutable, executable);
                selection->setFlags(executable ? Qt::ItemIsEnabled | Qt::ItemIsUserCheckable
                                               : Qt::NoItemFlags);
                if (!executable)
                    selection->setCheckState(Qt::Unchecked);
                if (auto *manualEditor = table->cellWidget(row, kColumnConfiguredValue))
                    manualEditor->setEnabled(isManualTransferMode() && executable);
                // 保留编辑器、勾选和手动值；同一 RCD 的投影行同步，但不动无关行。
                if (auto *editor = qobject_cast<QComboBox *>(table->cellWidget(row, kColumnChildSignal))) {
                    const QSignalBlocker editorBlocker(editor);
                    editor->setCurrentIndex(editor->findData(memberId));
                    syncChildSignalCell(table, row, editor);
                }
                table->item(row, kColumnScdReference)->setText(mapping.scdReference);
                table->item(row, kColumnScdReference)->setData(Qt::UserRole, mapping.id);
                table->item(row, kColumnIedName)->setText(mapping.iedName);
                setStatusItem(table, row, kColumnMappingStatus, mappingStatus,
                              candidates.size() == 1 && mapping.scdPointId > 0
                                  ? StatusTone::Warning : StatusTone::Error);
                setStatusItem(table, row, kColumnExecutionStatus,
                    executable ? QStringLiteral("可执行") : QStringLiteral("不可执行"),
                    executable ? StatusTone::Success : StatusTone::Error, code);
                table->item(row, kColumnReason)->setText(code);
                table->item(row, kColumnSentValue)->setText({});
                table->item(row, kColumnFinishedAt)->setText({});
                refilterRow(table, row);
            }
            executableCount += selection && selection->data(kRoleExecutable).toBool();
            unmappedCount += table->item(row, kColumnReason)->text() == QStringLiteral("UNMAPPED");
        }
    }
    setTaskStatistics(pointType, table->rowCount(), executableCount, unmappedCount);
    setRunStatistics(pointType, qMax(0, m_runSucceededCounts.value(pointType) - int(removedSuccess)),
                     qMax(0, m_runFailedCounts.value(pointType) - int(removedFailure)));
    updateActionButtons();
}

bool SequenceForwardingController::isManualTransferMode() const
{
    return ui->rdo_sequence_forwarding_manual->isChecked();
}

void SequenceForwardingController::applyTransferMode(int pointType)
{
    const bool manual = isManualTransferMode();
    const bool running = m_engine && m_engine->isRunning();
    const auto mode = qMakePair(manual, running);
    if (m_appliedTransferModes.contains(pointType)
        && m_appliedTransferModes.value(pointType) == mode)
        return;
    m_appliedTransferModes.insert(pointType, mode);
    QTableWidget *table = tableForType(ui, pointType);
    table->setColumnHidden(kColumnConfiguredValue, !manual);

    if (pointType == PointType::YX) {
        for (QWidget *widget : {static_cast<QWidget *>(ui->cmb_sequence_forwarding_yx_bulk_value),
                                static_cast<QWidget *>(ui->btn_sequence_forwarding_yx_apply_bulk_value)}) {
            widget->setVisible(manual);
            widget->setEnabled(manual && !running);
        }
        for (QWidget *widget : {static_cast<QWidget *>(ui->lbl_sequence_forwarding_interval),
                                static_cast<QWidget *>(ui->spb_sequence_forwarding_interval),
                                static_cast<QWidget *>(ui->lbl_sequence_forwarding_retry),
                                static_cast<QWidget *>(ui->spb_sequence_forwarding_retry),
                                static_cast<QWidget *>(ui->lbl_sequence_forwarding_yx_rule)}) {
            widget->setVisible(!manual);
            widget->setEnabled(!manual && !running);
        }
        ui->btn_sequence_forwarding_yx_start->setText(
            manual ? QStringLiteral("按设置值转发") : QStringLiteral("开始自动转发"));
    } else {
        for (QWidget *widget : {static_cast<QWidget *>(ui->le_sequence_forwarding_yc_bulk_value),
                                static_cast<QWidget *>(ui->btn_sequence_forwarding_yc_apply_bulk_value)}) {
            widget->setVisible(manual);
            widget->setEnabled(manual && !running);
        }
        for (QWidget *widget : {static_cast<QWidget *>(ui->lbl_sequence_forwarding_yc_interval),
                                static_cast<QWidget *>(ui->spb_sequence_forwarding_yc_interval),
                                static_cast<QWidget *>(ui->lbl_sequence_forwarding_yc_retry),
                                static_cast<QWidget *>(ui->spb_sequence_forwarding_yc_retry)}) {
            widget->setVisible(!manual);
            widget->setEnabled(!manual && !running);
        }
        // 偏移量同时服务手动和自动遥测，两种模式都应可直接查看和修改。
        for (QWidget *widget : {static_cast<QWidget *>(ui->lbl_sequence_forwarding_yc_offset),
                                static_cast<QWidget *>(ui->dsb_sequence_forwarding_yc_offset)}) {
            widget->setVisible(true);
            widget->setEnabled(!running);
        }
        ui->btn_sequence_forwarding_yc_start->setText(
            manual ? QStringLiteral("按设置值转发") : QStringLiteral("开始自动转发"));
    }
    for (int row = 0; row < table->rowCount(); ++row) {
        if (QWidget *editor = table->cellWidget(row, kColumnConfiguredValue)) {
            const bool executable = table->item(row, kColumnSelect)->data(kRoleExecutable).toBool();
            editor->setEnabled(manual && !running && executable);
        }
    }
}

void SequenceForwardingController::captureManualValues(QTableWidget *table, int pointType)
{
    if (!table)
        return;
    for (int row = 0; row < table->rowCount(); ++row) {
        const int rcdPointId = rcdPointIdForRow(table, row);
        if (rcdPointId <= 0)
            continue;
        const QVariant value = manualValueForRow(table, row, pointType);
        bool yxValue = false;
        double ycValue = 0.0;
        const bool valid = pointType == PointType::YX
            ? SequenceForwardingPolicy::manualYxValue(value, yxValue)
            : SequenceForwardingPolicy::manualYcValue(value, ycValue);
        if (valid)
            m_manualValues.insert(rcdPointId, value);
        else
            m_manualValues.remove(rcdPointId);
    }
}

QVariant SequenceForwardingController::manualValueForRow(QTableWidget *table, int row,
                                                          int pointType) const
{
    if (pointType == PointType::YX) {
        const auto *combo = qobject_cast<const QComboBox *>(
            table->cellWidget(row, kColumnConfiguredValue));
        return combo ? combo->currentData() : QVariant();
    }
    const auto *editor = qobject_cast<const QLineEdit *>(
        table->cellWidget(row, kColumnConfiguredValue));
    if (!editor || editor->text().trimmed().isEmpty())
        return {};
    bool ok = false;
    const double value = editor->text().trimmed().toDouble(&ok);
    return ok && !qIsNaN(value) && !qIsInf(value) ? QVariant(value) : QVariant();
}

void SequenceForwardingController::createManualValueEditor(QTableWidget *table, int row,
                                                            int pointType, int rcdPointId,
                                                            int pointNo)
{
    setTextItem(table, row, kColumnConfiguredValue, {});
    if (pointType == PointType::YX) {
        auto *combo = new QComboBox(table);
        combo->addItem(QStringLiteral("请选择"));
        combo->addItem(QStringLiteral("分"), false);
        combo->addItem(QStringLiteral("合"), true);
        const QVariant savedValue = m_manualValues.value(rcdPointId);
        if (savedValue.isValid() && savedValue.type() == QVariant::Bool)
            combo->setCurrentIndex(savedValue.toBool() ? 2 : 1);
        table->item(row, kColumnConfiguredValue)->setText(combo->currentIndex() > 0
            ? combo->currentText() : QString());
        table->setCellWidget(row, kColumnConfiguredValue, combo);
        connect(combo, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
                [this, table, row, rcdPointId, combo](int) {
            const QVariant value = combo->currentData();
            if (value.isValid())
                m_manualValues.insert(rcdPointId, value);
            else
                m_manualValues.remove(rcdPointId);
            if (QTableWidgetItem *display = table->item(row, kColumnConfiguredValue))
                display->setText(value.isValid() ? combo->currentText() : QString());
            updateActionButtons();
        });
        return;
    }

    auto *editor = new QLineEdit(table);
    editor->setPlaceholderText(QStringLiteral("请输入数值"));
    editor->setValidator(new QDoubleValidator(-1000000000.0, 1000000000.0, 3, editor));
    QVariant savedValue = m_manualValues.value(rcdPointId);
    double ycValue = 0.0;
    if (!SequenceForwardingPolicy::manualYcValue(savedValue, ycValue)
        && SequenceForwardingPolicy::initialManualYcValue(
               pointNo, ui->dsb_sequence_forwarding_yc_offset->value(), ycValue)) {
        // 新加载的遥测行直接提供可发送值，用户无需逐点输入即可双击转发。
        savedValue = ycValue;
        m_manualValues.insert(rcdPointId, savedValue);
    }
    if (SequenceForwardingPolicy::manualYcValue(savedValue, ycValue))
        editor->setText(QString::number(ycValue, 'f', 3));
    table->item(row, kColumnConfiguredValue)->setText(editor->text());
    table->setCellWidget(row, kColumnConfiguredValue, editor);
    connect(editor, &QLineEdit::textChanged, this,
            [this, table, row, rcdPointId, editor](const QString &text) {
        bool ok = false;
        const double value = text.trimmed().toDouble(&ok);
        if (ok && !qIsNaN(value) && !qIsInf(value))
            m_manualValues.insert(rcdPointId, value);
        else
            m_manualValues.remove(rcdPointId);
        if (QTableWidgetItem *display = table->item(row, kColumnConfiguredValue))
            display->setText(text.trimmed());
        updateActionButtons();
    });
}

SequenceForwardingConfig SequenceForwardingController::currentConfig() const
{
    SequenceForwardingConfig config;
    config.sendIntervalMs = ui->spb_sequence_forwarding_interval->value();
    config.ycValueOffset = ui->dsb_sequence_forwarding_yc_offset->value();
    config.retryCount = ui->spb_sequence_forwarding_retry->value();
    config.transferMode = isManualTransferMode()
        ? SequenceForwardingTransferMode::Manual : SequenceForwardingTransferMode::Automatic;
    return config;
}

void SequenceForwardingController::loadConfig()
{
    if (!DBManager::instance().isProjectOpen())
        return;
    const SequenceForwardingConfig config = DBManager::instance().loadSequenceForwardingConfig(
        DBManager::instance().currentProjectId());
    const QSignalBlocker intervalBlocker(ui->spb_sequence_forwarding_interval);
    const QSignalBlocker ycIntervalBlocker(ui->spb_sequence_forwarding_yc_interval);
    const QSignalBlocker ycBlocker(ui->dsb_sequence_forwarding_yc_offset);
    const QSignalBlocker retryBlocker(ui->spb_sequence_forwarding_retry);
    const QSignalBlocker ycRetryBlocker(ui->spb_sequence_forwarding_yc_retry);
    const QSignalBlocker manualBlocker(ui->rdo_sequence_forwarding_manual);
    const QSignalBlocker autoBlocker(ui->rdo_sequence_forwarding_automatic);
    ui->spb_sequence_forwarding_interval->setValue(config.sendIntervalMs);
    ui->spb_sequence_forwarding_yc_interval->setValue(config.sendIntervalMs);
    ui->dsb_sequence_forwarding_yc_offset->setValue(config.ycValueOffset);
    ui->spb_sequence_forwarding_retry->setValue(config.retryCount);
    ui->spb_sequence_forwarding_yc_retry->setValue(config.retryCount);
    ui->rdo_sequence_forwarding_manual->setChecked(
        config.transferMode == SequenceForwardingTransferMode::Manual);
    ui->rdo_sequence_forwarding_automatic->setChecked(
        config.transferMode == SequenceForwardingTransferMode::Automatic);
    applyTransferMode(PointType::YX);
    applyTransferMode(PointType::YC);
}

void SequenceForwardingController::saveConfig()
{
    if (!DBManager::instance().isProjectOpen() || (m_engine && m_engine->isRunning()))
        return;
    DBManager::instance().saveSequenceForwardingConfig(DBManager::instance().currentProjectId(),
                                                       currentConfig());
}

QVector<SequenceForwardingItem> SequenceForwardingController::buildSnapshot(
    int pointType, QString *errorMessage, int onlyRcdPointId, bool forceManual) const
{
    QVector<SequenceForwardingItem> snapshot;
    if (!DBManager::instance().isProjectOpen())
        return snapshot;

    if (errorMessage)
        errorMessage->clear();
    QSet<int> selectedRcdIds;
    QHash<int, QVariant> selectedManualValues;
    const bool manualSnapshot = forceManual || isManualTransferMode();
    QTableWidget *table = tableForType(ui, pointType);
    for (int row = 0; row < table->rowCount(); ++row) {
        const QTableWidgetItem *selectItem = table->item(row, kColumnSelect);
        if (!selectItem)
            continue;
        const int rcdPointId = rcdPointIdForRow(table, row);
        const bool selected = onlyRcdPointId > 0
            ? rcdPointId == onlyRcdPointId
            : selectItem->checkState() == Qt::Checked;
        if (selected && selectItem->data(kRoleExecutable).toBool()) {
            if (manualSnapshot) {
                const QVariant value = manualValueForRow(table, row, pointType);
                bool valid = false;
                bool yxValue = false;
                double ycValue = 0.0;
                valid = pointType == PointType::YX
                    ? SequenceForwardingPolicy::manualYxValue(value, yxValue)
                    : SequenceForwardingPolicy::manualYcValue(value, ycValue);
                if (!valid) {
                    if (errorMessage) {
                        *errorMessage = QStringLiteral("请为选中的%1点“%2”设置合法值。")
                            .arg(pointType == PointType::YX ? QStringLiteral("遥信")
                                                            : QStringLiteral("遥测"))
                            .arg(table->item(row, kColumnName)->text());
                    }
                    return {};
                }
                selectedManualValues.insert(rcdPointId, value);
            }
            selectedRcdIds.insert(rcdPointId);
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
    QHash<QString, ScdPointRecord> scdByReference;
    for (const auto &scd : DBManager::instance().loadScdPoints(projectId))
        scdByReference.insert(scd.reference, scd);
    for (const auto &rcd : DBManager::instance().loadRcdPoints(projectId)) {
        if (rcd.pointType != pointType || !selectedRcdIds.contains(rcd.id))
            continue;
        const auto candidates = mappingsByRcdPointId.value(rcd.id);
        if (candidates.size() != 1)
            continue;
        const bool mergedChildInUse = usesMergedChild(rcd, scdByReference);
        const PointMappingRecord mapping = effectiveMapping(
            rcd, candidates.constFirst(), scdByReference);
        const GatewayNetworkTarget gatewayTarget = gatewayNetworkTarget(rcd.reference);
        const bool validGateway = gatewayTarget.isValid() && mapping.id > 0;
        const bool validScdTarget = mapping.id > 0 && mapping.scdPointId > 0
            && !mapping.scdReference.isEmpty() && mapping.scdPointType == rcd.pointType;
        if (!validGateway && !validScdTarget) {
            continue;
        }
        SequenceForwardingItem item;
        // 合成信号的实际执行目标来自页面持久化的子信号选择，不能把原始
        // DST/DTS 核心映射误记为本次执行映射。
        item.mappingId = mergedChildInUse ? 0 : mapping.id;
        item.rcdPointId = rcd.id;
        item.scdPointId = validGateway ? 0 : mapping.scdPointId;
        item.orderIndex = rcd.orderIndex;
        item.pointNo = rcd.pointNo;
        item.pointType = rcd.pointType;
        item.pointName = rcd.name;
        item.rcdReference = rcd.reference;
        item.scdReference = validGateway ? rcd.reference : mapping.scdReference;
        item.iedName = validGateway ? gatewayTarget.iedName : mapping.iedName;
        item.testValue = selectedManualValues.value(rcd.id);
        snapshot.append(item);
    }
    return snapshot;
}

void SequenceForwardingController::startCurrentType(int pointType)
{
    startType(pointType);
}

void SequenceForwardingController::resetManualYcValues(double ycValueOffset)
{
    if (m_engine && m_engine->isRunning())
        return;
    QTableWidget *table = tableForType(ui, PointType::YC);
    for (int row = 0; row < table->rowCount(); ++row) {
        const int rcdPointId = rcdPointIdForRow(table, row);
        const auto rcd = m_taskRcdPoints.constFind(rcdPointId);
        double initialValue = 0.0;
        if (rcdPointId > 0 && rcd != m_taskRcdPoints.constEnd()
            && SequenceForwardingPolicy::initialManualYcValue(
                rcd->pointNo, ycValueOffset, initialValue)) {
            // 批量重算只在末尾刷新一次按钮，避免大表按行触发全表扫描。
            setManualValueForRow(table, PointType::YC, row, initialValue, false);
        }
    }
    updateActionButtons();
}

bool SequenceForwardingController::isSinglePointChannelReady(QTableWidget *table, int row) const
{
    if (!m_engine || !table || row < 0 || row >= table->rowCount())
        return false;
    const QTableWidgetItem *referenceItem = table->item(row, kColumnRcdReference);
    const bool gatewayAction = referenceItem
        && gatewayNetworkTarget(referenceItem->text()).isValid();
    if (gatewayAction)
        return m_engine->isServerRunning();
    const QTableWidgetItem *targetItem = table->item(row, kColumnScdReference);
    const QString targetReference = targetItem ? targetItem->text().trimmed() : QString();
    const int pointType = table == ui->tbw_sequence_forwarding_yx
        ? PointType::YX : PointType::YC;
    // 单点入口必须检查当前目标 IED，不能被其他 IED 的在线 association 误放行。
    return !targetReference.isEmpty() && m_engine->isPointReady(targetReference, pointType);
}

bool SequenceForwardingController::setManualValueForRow(QTableWidget *table, int pointType,
                                                         int row, const QVariant &value,
                                                         bool updateActions)
{
    const int rcdPointId = rcdPointIdForRow(table, row);
    if (rcdPointId <= 0)
        return false;

    if (pointType == PointType::YX) {
        bool yxValue = false;
        if (!SequenceForwardingPolicy::manualYxValue(value, yxValue))
            return false;
        auto *combo = qobject_cast<QComboBox *>(
            table->cellWidget(row, kColumnConfiguredValue));
        if (!combo)
            return false;
        {
            const QSignalBlocker blocker(combo);
            combo->setCurrentIndex(yxValue ? 2 : 1);
        }
        m_manualValues.insert(rcdPointId, yxValue);
        if (QTableWidgetItem *display = table->item(row, kColumnConfiguredValue))
            display->setText(yxValue ? QStringLiteral("合") : QStringLiteral("分"));
    } else {
        double ycValue = 0.0;
        if (!SequenceForwardingPolicy::manualYcValue(value, ycValue))
            return false;
        auto *editor = qobject_cast<QLineEdit *>(
            table->cellWidget(row, kColumnConfiguredValue));
        if (!editor)
            return false;
        const QString text = QString::number(ycValue, 'f', 3);
        {
            const QSignalBlocker blocker(editor);
            editor->setText(text);
        }
        m_manualValues.insert(rcdPointId, ycValue);
        if (QTableWidgetItem *display = table->item(row, kColumnConfiguredValue))
            display->setText(text);
    }
    if (updateActions)
        updateActionButtons();
    return true;
}

void SequenceForwardingController::advanceSingleManualYcValue(
    const SequenceForwardingResult &result)
{
    if (result.item.rcdPointId != m_advancingManualYcPointId)
        return;
    // 一个单点运行只产生一个最终结果；无论成功失败都先清标记，避免重复推进。
    m_advancingManualYcPointId = 0;
    if (result.item.pointType != PointType::YC
        || result.status != QLatin1String("COMPLETED")) {
        return;
    }

    double sentValue = 0.0;
    double nextValue = 0.0;
    if (!SequenceForwardingPolicy::manualYcValue(result.sentValue, sentValue)
        || !SequenceForwardingPolicy::nextManualYcValue(
               sentValue, ui->dsb_sequence_forwarding_yc_offset->value(), nextValue)) {
        return;
    }
    QTableWidget *table = tableForType(ui, PointType::YC);
    for (int row = 0; row < table->rowCount(); ++row) {
        if (rcdPointIdForRow(table, row) == result.item.rcdPointId) {
            setManualValueForRow(table, PointType::YC, row, nextValue);
            return;
        }
    }
}

void SequenceForwardingController::syncFailedSingleYxValue(
    const SequenceForwardingResult &result)
{
    if (result.item.pointType != PointType::YX || !result.item.initialValue.isValid()
        || result.status == QLatin1String("COMPLETED")) {
        return;
    }

    bool currentValue = false;
    if (!m_engine->readCurrentYxValue(result.item.scdReference, currentValue)
        && !SequenceForwardingPolicy::manualYxValue(result.item.initialValue, currentValue)) {
        return;
    }
    QTableWidget *table = tableForType(ui, PointType::YX);
    for (int row = 0; row < table->rowCount(); ++row) {
        if (rcdPointIdForRow(table, row) == result.item.rcdPointId) {
            setManualValueForRow(table, PointType::YX, row, currentValue);
            return;
        }
    }
}

bool SequenceForwardingController::ensureSinglePointManualValue(QTableWidget *table,
                                                                 int pointType, int row)
{
    if (!isManualTransferMode())
        return true;

    const QVariant currentValue = manualValueForRow(table, row, pointType);
    bool yxValue = false;
    double ycValue = 0.0;
    const bool valid = pointType == PointType::YX
        ? SequenceForwardingPolicy::manualYxValue(currentValue, yxValue)
        : SequenceForwardingPolicy::manualYcValue(currentValue, ycValue);
    if (valid)
        return true;

    if (pointType == PointType::YC) {
        const int rcdPointId = rcdPointIdForRow(table, row);
        double initialValue = 0.0;
        // 遥测空值按共享偏移量恢复，保证双击入口不再要求用户补充输入。
        return SequenceForwardingPolicy::initialManualYcValue(
                   m_taskRcdPoints.value(rcdPointId).pointNo,
                   ui->dsb_sequence_forwarding_yc_offset->value(), initialValue)
            && setManualValueForRow(table, pointType, row, initialValue);
    }

    const QTableWidgetItem *masterNameItem = table->item(row, kColumnMasterName);
    const QTableWidgetItem *rcdNameItem = table->item(row, kColumnName);
    QString pointName = masterNameItem ? masterNameItem->text().trimmed() : QString();
    if (pointName.isEmpty() || pointName == QLatin1String("—"))
        pointName = rcdNameItem ? rcdNameItem->text().trimmed() : QString();
    if (pointName.isEmpty())
        pointName = QStringLiteral("当前点");

    bool accepted = false;
    const QString selected = QInputDialog::getItem(
        table->window(), QStringLiteral("设置遥信转发值"),
        QStringLiteral("主站点“%1”尚未设置值，请选择本次转发值：").arg(pointName),
        {QStringLiteral("分"), QStringLiteral("合")}, 0, false, &accepted);
    if (!accepted)
        return false;

    return setManualValueForRow(table, pointType, row,
                                selected == QLatin1String("合"));
}

void SequenceForwardingController::startSinglePoint(QTableWidget *table, int pointType, int row,
                                                     bool useInvertedYxValue)
{
    if (!m_engine || !table || row < 0 || row >= table->rowCount())
        return;
    const QTableWidgetItem *selectItem = table->item(row, kColumnSelect);
    if (!selectItem || !selectItem->data(kRoleExecutable).toBool())
        return;
    // 运行中先走现有拒绝提示，不能在无法启动时再弹出值输入框。
    if (m_engine->isRunning()) {
        startType(pointType, rcdPointIdForRow(table, row), useInvertedYxValue);
        return;
    }
    if (!isSinglePointChannelReady(table, row)) {
        const QTableWidgetItem *referenceItem = table->item(row, kColumnRcdReference);
        const bool gatewayAction = referenceItem
            && gatewayNetworkTarget(referenceItem->text()).isValid();
        if (!m_engine->isServerRunning()) {
            setStatusText(pointType,
                          QStringLiteral("无法转发：请先启动 IEC 61850 Server。"));
        } else if (!gatewayAction) {
            setStatusText(pointType,
                          QStringLiteral("无法转发：目标 IED 未连接或点位当前不可用。"));
        }
        updateActionButtons();
        return;
    }
    const bool invertedYx = useInvertedYxValue && pointType == PointType::YX;
    bool currentYxValue = false;
    if (invertedYx) {
        const QTableWidgetItem *referenceItem = table->item(row, kColumnScdReference);
        const QString reference = referenceItem ? referenceItem->text().trimmed() : QString();
        // 表格设置值可能过期；每次双击都读取 Server 当前模型，再发送其反值。
        if (reference.isEmpty()
            || !m_engine->readCurrentYxValue(reference, currentYxValue)) {
            setStatusText(pointType, QStringLiteral("无法转发：无法读取当前遥信值。"));
            return;
        }
        if (!setManualValueForRow(table, pointType, row, !currentYxValue)) {
            return;
        }
    } else if (!ensureSinglePointManualValue(table, pointType, row)) {
        return;
    }
    const bool advanceManualYc = pointType == PointType::YC && isManualTransferMode();
    if (!startType(pointType, rcdPointIdForRow(table, row), invertedYx, advanceManualYc,
                   invertedYx ? QVariant(currentYxValue) : QVariant())
        && invertedYx) {
        // 读取后若任务尚未真正启动，恢复实时值，不能把计划值伪装成已落地状态。
        setManualValueForRow(table, pointType, row, currentYxValue);
    }
}

bool SequenceForwardingController::startType(int pointType, int onlyRcdPointId, bool forceManual,
                                             bool advanceManualYcAfterSuccess,
                                             const QVariant &singleInitialYxValue)
{
    if (!m_engine)
        return false;
    // 同一 Eengine 同一时刻只能运行一个类型的任务；运行中直接拒绝并发启动。
    if (m_engine->isRunning()) {
        setStatusText(pointType, QStringLiteral("已有任务在运行，请先等待完成或停止。"));
        return false;
    }
    m_advancingManualYcPointId = 0;
    QString snapshotError;
    auto snapshot = buildSnapshot(pointType, &snapshotError, onlyRcdPointId, forceManual);
    if (snapshot.isEmpty()) {
        setStatusText(pointType, snapshotError.isEmpty()
                      ? QStringLiteral("没有选中的可执行点，无法开始转发。") : snapshotError);
        return false;
    }
    if (singleInitialYxValue.isValid() && pointType == PointType::YX
        && snapshot.size() == 1) {
        snapshot[0].initialValue = singleInitialYxValue;
    }
    const SequenceForwardingConfig savedConfig = currentConfig();
    if (!DBManager::instance().saveSequenceForwardingConfig(
            DBManager::instance().currentProjectId(), savedConfig)) {
        setStatusText(pointType, QStringLiteral("无法保存发送参数，未开始转发。"));
        return false;
    }
    // 手动模式的值与顺序已在任务项快照中固定，不沿用自动模式的等待或重试策略。
    SequenceForwardingConfig config = savedConfig;
    if (forceManual)
        config.transferMode = SequenceForwardingTransferMode::Manual;
    if (config.transferMode == SequenceForwardingTransferMode::Manual) {
        config.sendIntervalMs = 0;
        config.retryCount = 0;
    }
    std::sort(snapshot.begin(), snapshot.end(), [](const SequenceForwardingItem &left,
                                                    const SequenceForwardingItem &right) {
        return left.orderIndex == right.orderIndex
            ? left.rcdPointId < right.rcdPointId : left.orderIndex < right.orderIndex;
    });
    if (!SequenceForwardingPolicy::isOrderValid(snapshot)) {
        setStatusText(pointType, QStringLiteral("所选点的 RCD 顺序存在缺失或重复，无法开始转发。"));
        return false;
    }
    if (!m_engine->canStart(snapshot, config)) {
        setStatusText(pointType, QStringLiteral("无法开始：IEC 61850 Server、所需客户端或任务快照未就绪。"));
        updateActionButtons();
        return false;
    }
    // 在引擎排队调度前原子保存全量快照，停止后的未执行点也能进入报告。
    const int runId = DBManager::instance().beginSequenceForwardingRunWithSnapshot(
        DBManager::instance().currentProjectId(), pointType, snapshot, config,
        DBManager::instance().currentUsername());
    if (runId <= 0) {
        setStatusText(pointType, QStringLiteral("无法创建完整运行快照，未开始转发。"));
        return false;
    }
    m_activeRunId = runId;
    m_activeProjectId = DBManager::instance().currentProjectId();
    m_activePointType = pointType;
    m_persistenceFailed = false;
    setRunStatistics(pointType, 0, 0);
    QSet<int> selectedIds;
    for (const auto &item : snapshot)
        selectedIds.insert(item.rcdPointId);
    SequenceForwardingTable::beginRun(tableForType(ui, pointType), selectedIds);
    m_advancingManualYcPointId = advanceManualYcAfterSuccess
        && config.transferMode == SequenceForwardingTransferMode::Manual
        && pointType == PointType::YC && snapshot.size() == 1
        ? onlyRcdPointId : 0;
    if (!m_engine->start(snapshot, config)) {
        DBManager::instance().finishSequenceForwardingRun(
            m_activeRunId, QStringLiteral("START_FAILED"), 0, 0, 0);
        m_activeRunId = 0;
        m_activeProjectId = 0;
        m_activePointType = PointType::Unknown;
        m_advancingManualYcPointId = 0;
        setStatusText(pointType, QStringLiteral("启动前链路状态发生变化，任务未执行。"));
        return false;
    }
    return true;
}

void SequenceForwardingController::updateActionButtons()
{
    const bool running = m_engine && m_engine->isRunning();
    const bool paused = m_engine && m_engine->isPaused();
    const bool linkReady = m_engine && m_engine->isLinkReady();
    const bool serverRunning = m_engine && m_engine->isServerRunning();
    const auto canStartChecked = [this, linkReady, serverRunning](QTableWidget *table,
                                                                  int pointType) {
        bool hasChecked = false;
        bool hasOrdinaryPoint = false;
        for (int row = 0; row < table->rowCount(); ++row) {
            if (table->item(row, kColumnSelect)->checkState() == Qt::Checked
                && table->item(row, kColumnSelect)->data(kRoleExecutable).toBool()) {
                hasChecked = true;
                hasOrdinaryPoint |= !gatewayNetworkTarget(
                    table->item(row, kColumnRcdReference)->text()).isValid();
                if (!isManualTransferMode())
                    continue;
                const QVariant value = manualValueForRow(table, row, pointType);
                bool yxValue = false;
                double ycValue = 0.0;
                if (!(pointType == PointType::YX
                      ? SequenceForwardingPolicy::manualYxValue(value, yxValue)
                      : SequenceForwardingPolicy::manualYcValue(value, ycValue)))
                    return false;
            }
        }
        return hasChecked && (hasOrdinaryPoint ? linkReady : serverRunning);
    };
    ui->btn_sequence_forwarding_yx_start->setEnabled(!running
        && canStartChecked(ui->tbw_sequence_forwarding_yx, PointType::YX));
    ui->btn_sequence_forwarding_yc_start->setEnabled(!running
        && canStartChecked(ui->tbw_sequence_forwarding_yc, PointType::YC));
    const QString startTip = serverRunning
        ? (linkReady ? QString()
                     : QStringLiteral("普通数据点需至少一个 Client 已连接；通信控制点可直接执行"))
        : QStringLiteral("需先启动 IEC 61850 Server");
    ui->btn_sequence_forwarding_yx_start->setToolTip(startTip);
    ui->btn_sequence_forwarding_yc_start->setToolTip(startTip);
    for (QPushButton *button : {ui->btn_sequence_forwarding_yx_pause,
                                ui->btn_sequence_forwarding_yc_pause}) {
        button->setEnabled(running);
        button->setText(paused ? QStringLiteral("继续") : QStringLiteral("暂停"));
    }
    ui->btn_sequence_forwarding_yx_stop->setEnabled(running);
    ui->btn_sequence_forwarding_yc_stop->setEnabled(running);
    for (QRadioButton *button : {ui->rdo_sequence_forwarding_manual,
                                 ui->rdo_sequence_forwarding_automatic}) {
        button->setEnabled(!running);
    }
    for (QCheckBox *filter : {ui->chk_sequence_forwarding_yx_failures_only,
                              ui->chk_sequence_forwarding_yc_failures_only}) {
        filter->setEnabled(!running);
    }
    applyTransferMode(PointType::YX);
    applyTransferMode(PointType::YC);
    setTaskTableInteractionLocked(ui->tbw_sequence_forwarding_yx, running);
    setTaskTableInteractionLocked(ui->tbw_sequence_forwarding_yc, running);
}

void SequenceForwardingController::updateRowState(const SequenceForwardingResult &result)
{
    SequenceForwardingResultRecord record;
    record.rcdPointId = result.item.rcdPointId;
    record.status = result.status;
    record.sentValue = result.sentValue;
    record.reason = result.reason;
    record.finishedAt = result.finishedAt;
    SequenceForwardingTable::applyResult(tableForType(ui, result.item.pointType), record);
    if (result.status == QLatin1String("COMPLETED"))
        ++m_runSucceededCounts[result.item.pointType];
    else if (result.status != QLatin1String("PENDING"))
        ++m_runFailedCounts[result.item.pointType];
    setRunStatistics(result.item.pointType, m_runSucceededCounts.value(result.item.pointType),
                     m_runFailedCounts.value(result.item.pointType));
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
    if (!finished) {
        m_persistenceFailed = true;
        setStatusText(m_activePointType, QStringLiteral("转发结束，但运行摘要保存失败。"));
    }
    // 最终画面与报告均从落库明细投影，覆盖写入失败、未执行和停止前的“执行中”。
    auto records = DBManager::instance().loadSequenceForwardingResults(m_activeRunId);
    auto *table = tableForType(ui, m_activePointType);
    for (auto &record : records) {
        if (record.status == QLatin1String("IN_PROGRESS")) {
            // 收口写库也失败时，仅在页面明确标注未知，不能留下仍在执行的假象。
            record.status = QStringLiteral("UNKNOWN");
            record.reason = QStringLiteral("最终记录保存失败，请核对实际模型状态");
        }
        SequenceForwardingTable::applyResult(table, record);
    }
    const auto summary = SequenceForwardingPolicy::summarizeResults({}, records);
    setRunStatistics(m_activePointType, summary.succeededCount, summary.failedCount);
    refilterTable(table);
    m_activeRunId = 0;
    m_activeProjectId = 0;
    m_activePointType = PointType::Unknown;
    Q_UNUSED(total)
    emit reportDataChanged();
    if (m_resetPending)
        reset();
}

void SequenceForwardingController::setStatusText(int pointType, const QString &text)
{
    // 当前界面将任务统计单独展示，状态信息保留在任务表提示中，
    // 避免覆盖“总数 / 可执行 / 未映射”三个固定统计标签。
    QTableWidget *table = tableForType(ui, pointType);
    table->setToolTip(text);
    table->setStatusTip(text);
}

void SequenceForwardingController::setTaskStatistics(int pointType, int total, int executable,
                                                      int unmapped)
{
    if (pointType == PointType::YX) {
        ui->lbl_sequence_forwarding_yx_total->setText(
            QStringLiteral("遥信总数：%1").arg(total));
        ui->lbl_sequence_forwarding_yx_executable->setText(
            QStringLiteral("可执行：%1").arg(executable));
        ui->lbl_sequence_forwarding_yx_unmapped->setText(
            QStringLiteral("未映射：%1").arg(unmapped));
        return;
    }
    ui->lbl_sequence_forwarding_yc_total->setText(
        QStringLiteral("遥测总数：%1").arg(total));
    ui->lbl_sequence_forwarding_yc_executable->setText(
        QStringLiteral("可执行：%1").arg(executable));
    ui->lbl_sequence_forwarding_yc_unmapped->setText(
        QStringLiteral("未映射：%1").arg(unmapped));
}

void SequenceForwardingController::setRunStatistics(int pointType, int succeeded, int failed)
{
    m_runSucceededCounts.insert(pointType, succeeded);
    m_runFailedCounts.insert(pointType, failed);
    if (pointType == PointType::YX) {
        ui->lbl_sequence_forwarding_yx_succeeded->setText(
            QStringLiteral("成功：%1").arg(succeeded));
        ui->lbl_sequence_forwarding_yx_failed->setText(
            QStringLiteral("异常：%1").arg(failed));
        return;
    }
    ui->lbl_sequence_forwarding_yc_succeeded->setText(
        QStringLiteral("成功：%1").arg(succeeded));
    ui->lbl_sequence_forwarding_yc_failed->setText(
        QStringLiteral("异常：%1").arg(failed));
}
