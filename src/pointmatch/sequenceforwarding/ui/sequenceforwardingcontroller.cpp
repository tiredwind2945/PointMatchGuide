#include "projectdata/pointtypes.h"
#include "sequenceforwardingcontroller.h"
#include "sequenceforwardingtable.h"

#include "pointmatch/sequenceforwarding/core/sequenceforwardingengine.h"
#include "pointmatch/sequenceforwarding/core/sequenceforwarding.h"
#include "pointmatch/common/core/projectmode.h"
#include "projectdata/matching/refmatcher.h"
#include "projectdata/matching/gatewaynetworkpolicy.h" // 通信控制点没有 SCD 叶子，需单独展示与准入。
#include "projectdata/import/projectmanager.h"
#include "ui/widgets/filterheaderview.h"
#include "store/facade/dbmanager.h"
#include "ui/helpers/simuuihelper.h"

#include <QAction>
#include <QAbstractItemView>
#include <algorithm>
#include <QCheckBox>
#include <QColor>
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
#include <QMenu>
#include <QPalette>
#include <QRadioButton>
#include <QStyle>
#include <QTimer>

#include <array>
#include <qmath.h>

#include <memory>
#include <utility>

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
constexpr const char *kPropertyTaskSelectionEnabled = "sequenceTaskSelectionEnabled";
constexpr int kFullAutoResizeRowLimit = 500;

QString pointContext(const QTableWidget *table, int row)
{
    if (!table || row < 0 || row >= table->rowCount())
        return {};
    const auto textAt = [table, row](int column) {
        const QTableWidgetItem *item = table->item(row, column);
        return item ? item->text().trimmed() : QString();
    };
    const QString name = !textAt(kColumnMasterName).isEmpty()
        ? textAt(kColumnMasterName) : textAt(kColumnName);
    QStringList fields;
    if (!name.isEmpty())
        fields.append(QStringLiteral("点位“%1”").arg(name));
    if (!textAt(kColumnPointNo).isEmpty())
        fields.append(QStringLiteral("RCD 点号 %1").arg(textAt(kColumnPointNo)));
    if (!textAt(kColumnIedName).isEmpty())
        fields.append(QStringLiteral("IED %1").arg(textAt(kColumnIedName)));
    if (!textAt(kColumnScdReference).isEmpty())
        fields.append(QStringLiteral("Reference %1").arg(textAt(kColumnScdReference)));
    return fields.join(QStringLiteral("，"));
}

PointMatchStatusLevel sequenceStatusLevel(const QString &text)
{
    if (text.contains(QStringLiteral("保存失败"))
        || text.contains(QStringLiteral("记录收口失败"))
        || text.contains(QStringLiteral("摘要保存失败"))) {
        return PointMatchStatusLevel::Error;
    }
    if (text.startsWith(QStringLiteral("正在"))
        || text.contains(QStringLiteral("已开始"))) {
        return PointMatchStatusLevel::Running;
    }
    if (text.startsWith(QStringLiteral("就绪"))
        || text.startsWith(QStringLiteral("自动转发待开始"))
        || text.startsWith(QStringLiteral("手动转发待开始"))) {
        return PointMatchStatusLevel::Ready;
    }
    if (text.contains(QStringLiteral("已结束"))
        || (text.startsWith(QStringLiteral("转发完成"))
            && !text.contains(QStringLiteral("失败点")))) {
        return PointMatchStatusLevel::Success;
    }
    return PointMatchStatusLevel::Warning;
}

QString sequenceStatusSummary(const QString &text)
{
    if (text.startsWith(QStringLiteral("无法转发")))
        return QStringLiteral("无法转发当前点");
    if (text.startsWith(QStringLiteral("无法继续")))
        return QStringLiteral("任务暂时无法继续");
    if (text.contains(QStringLiteral("保存失败"))
        || text.contains(QStringLiteral("记录收口失败")))
        return QStringLiteral("转发记录保存失败");
    if (text.startsWith(QStringLiteral("正在转发")))
        return QStringLiteral("正在执行顺序转发");
    if (text.startsWith(QStringLiteral("就绪")))
        return QStringLiteral("顺序任务已加载");
    if (text.startsWith(QStringLiteral("自动转发待开始")))
        return QStringLiteral("自动转发待开始");
    if (text.startsWith(QStringLiteral("手动转发待开始")))
        return QStringLiteral("手动转发待开始");
    if (text.startsWith(QStringLiteral("转发完成（含失败点）")))
        return QStringLiteral("转发完成，存在失败点");
    if (text.startsWith(QStringLiteral("转发完成")))
        return QStringLiteral("顺序转发完成");
    if (text.contains(QStringLiteral("已开始")))
        return QStringLiteral("手动转发批次已开始");
    if (text.contains(QStringLiteral("已结束")))
        return QStringLiteral("手动转发批次已结束");
    if (text.startsWith(QStringLiteral("自动转发已暂停")))
        return QStringLiteral("自动转发已暂停");
    if (text.startsWith(QStringLiteral("自动转发已跳过")))
        return QStringLiteral("当前点已跳过，继续转发");
    if (text.contains(QStringLiteral("无法开始")) || text.contains(QStringLiteral("未开始")))
        return QStringLiteral("未开始顺序转发");
    if (text.contains(QStringLiteral("已停止")))
        return QStringLiteral("顺序转发已停止");
    return QStringLiteral("顺序转发操作提示");
}

QString sequenceStatusDetail(const QString &text)
{
    if (text.startsWith(QStringLiteral("自动转发待开始"))
        || text.startsWith(QStringLiteral("手动转发待开始"))) {
        return text;
    }

    QString hint;
    if (text.contains(QStringLiteral("Server 未启动"))) {
        hint = QStringLiteral("处理建议：先启动 IEC 61850 Server，再重新执行。");
    } else if (text.contains(QStringLiteral("Client"))
               || text.contains(QStringLiteral("IED 未连接"))) {
        hint = QStringLiteral("处理建议：确认目标 IED 的 IEC 61850 Client 已建立 Association。");
    } else if (text.contains(QStringLiteral("Reference"))
               || text.contains(QStringLiteral("点位不存在"))
               || text.contains(QStringLiteral("映射"))) {
        hint = QStringLiteral("处理建议：刷新任务表并核对 RCD→SCD 映射、IED 和 Reference。");
    } else if (text.contains(QStringLiteral("顺序存在缺失或重复"))) {
        hint = QStringLiteral("处理建议：检查 RCD 同类型点的顺序字段，修正缺失或重复项后重新导入。");
    } else if (text.contains(QStringLiteral("保存失败"))
               || text.contains(QStringLiteral("数据库"))) {
        hint = QStringLiteral("处理建议：检查工程目录写权限和 project.db 状态；本轮不要按成功处理。");
    } else if (text.contains(QStringLiteral("手动转发"))
               || text.contains(QStringLiteral("手动批次"))) {
        hint = QStringLiteral("处理建议：选择手动转发，开始手动批次后再双击主站点名。");
    }
    return hint.isEmpty() ? text : text + QLatin1Char(' ') + hint;
}

enum class StatusTone {
    Neutral,
    Success,
    Ready,
    Accepted,
    Warning,
    Error,
    Progress
};

void setTextItem(QTableWidget *table, int row, int column, const QString &text)
{
    auto item = std::make_unique<QTableWidgetItem>(text);
    table->setItem(row, column, item.release());
}

QString pointReadinessReason(PointMatchReadiness readiness)
{
    switch (readiness) {
    case PointMatchReadiness::ServerStopped:
        return QStringLiteral("IEC 61850 Server 未启动");
    case PointMatchReadiness::ClientDisconnected:
        return QStringLiteral("IEC 61850 Client 未连接");
    case PointMatchReadiness::IedDisconnected:
        return QStringLiteral("目标 IED 未连接");
    case PointMatchReadiness::ReferenceUnavailable:
        return QStringLiteral("IEC 61850 点位不存在或 Reference 不可用");
    case PointMatchReadiness::PointStopped:
        return QStringLiteral("目标点位未运行");
    case PointMatchReadiness::TypeMismatch:
        return QStringLiteral("目标点位类型不匹配");
    case PointMatchReadiness::Ready:
        return {};
    }
    return QStringLiteral("通信状态未知");
}

QString pointReadinessCode(PointMatchReadiness readiness)
{
    switch (readiness) {
    case PointMatchReadiness::ServerStopped: return QStringLiteral("SERVER_STOPPED");
    case PointMatchReadiness::ClientDisconnected: return QStringLiteral("CLIENT_DISCONNECTED");
    case PointMatchReadiness::IedDisconnected: return QStringLiteral("IED_DISCONNECTED");
    case PointMatchReadiness::ReferenceUnavailable: return QStringLiteral("REFERENCE_UNAVAILABLE");
    case PointMatchReadiness::PointStopped: return QStringLiteral("POINT_STOPPED");
    case PointMatchReadiness::TypeMismatch: return QStringLiteral("TYPE_MISMATCH");
    case PointMatchReadiness::Ready: return {};
    }
    return QStringLiteral("READINESS_UNKNOWN");
}

QString reasonToolTip(const QString &reason, const QString &code)
{
    return code.isEmpty() ? reason : QStringLiteral("%1\n原因代码：%2").arg(reason, code);
}

QString forwardingItemContext(const SequenceForwardingItem &item)
{
    QStringList fields;
    if (!item.pointName.trimmed().isEmpty())
        fields.append(QStringLiteral("点位“%1”").arg(item.pointName.trimmed()));
    if (item.pointNo > 0)
        fields.append(QStringLiteral("RCD 点号 %1").arg(item.pointNo));
    if (!item.iedName.trimmed().isEmpty())
        fields.append(QStringLiteral("IED %1").arg(item.iedName.trimmed()));
    if (!item.scdReference.trimmed().isEmpty())
        fields.append(QStringLiteral("Reference %1").arg(item.scdReference.trimmed()));
    return fields.join(QStringLiteral("，"));
}

/// 为关键状态列提供一致的颜色和标准图标，文本仍保留以便筛选、复制和导出核对。
void setStatusItem(QTableWidget *table, int row, int column, const QString &text,
                   StatusTone tone, const QString &toolTip = {})
{
    setTextItem(table, row, column, text);
    QTableWidgetItem *item = table->item(row, column);
    if (!item)
        return;

    QIcon statusIcon;
    QColor color = QApplication::palette().color(QPalette::Text);
    switch (tone) {
    case StatusTone::Success:
        statusIcon = QApplication::style()->standardIcon(QStyle::SP_DialogApplyButton);
        color = QColor(0, 128, 0);
        break;
    case StatusTone::Ready:
        statusIcon = SequenceForwardingTable::executionStatusIcon(
            SequenceForwardingTable::ExecutionStatusVisual::Ready);
        color = QColor(0, 90, 180);
        break;
    case StatusTone::Accepted:
        statusIcon = SequenceForwardingTable::executionStatusIcon(
            SequenceForwardingTable::ExecutionStatusVisual::Accepted);
        color = QColor(156, 100, 0);
        break;
    case StatusTone::Warning:
        statusIcon = QApplication::style()->standardIcon(QStyle::SP_MessageBoxWarning);
        color = QColor(180, 110, 0);
        break;
    case StatusTone::Error:
        statusIcon = QApplication::style()->standardIcon(QStyle::SP_MessageBoxCritical);
        color = QColor(190, 35, 35);
        break;
    case StatusTone::Progress:
        statusIcon = QApplication::style()->standardIcon(QStyle::SP_BrowserReload);
        color = QColor(0, 90, 180);
        break;
    case StatusTone::Neutral:
        break;
    }
    item->setForeground(color);
    if (!statusIcon.isNull())
        item->setIcon(statusIcon);
    item->setToolTip(toolTip.isEmpty() ? text : toolTip);
}

/// 任务表不展示顺序列；行关联仍以 RCD 主键保存到选择项，避免依赖行号。
int rcdPointIdForRow(const QTableWidget *table, int row)
{
    const QTableWidgetItem *selectItem = table ? table->item(row, kColumnSelect) : nullptr;
    return selectItem ? selectItem->data(kRoleRcdPointId).toInt() : 0;
}

QTableWidget *tableForType(const SequenceForwardingView &view, int pointType)
{
    return pointType == PointType::YX
        ? view.tbw_sequence_forwarding_yx : view.tbw_sequence_forwarding_yc;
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

SequenceForwardingController::SequenceForwardingController(const SequenceForwardingView &view,
                                                           SequenceForwardingEngine *engine,
                                                           ManualSessionConfirmation confirmation)
    : QObject(nullptr)
    , m_view(view)
    , m_engine(engine)
    , m_manualSessionConfirmation(std::move(confirmation))
{
    m_runtimeReasonRefreshTimer.setSingleShot(true);
    m_runtimeReasonRefreshTimer.setInterval(100);
    connect(&m_runtimeReasonRefreshTimer, &QTimer::timeout, this,
            &SequenceForwardingController::refreshRuntimeUnavailableReasons);
}

void SequenceForwardingController::init()
{
    setupTable(m_view.tbw_sequence_forwarding_yx);
    setupTable(m_view.tbw_sequence_forwarding_yc);
    setupFilterHeader(m_view.tbw_sequence_forwarding_yx);
    setupFilterHeader(m_view.tbw_sequence_forwarding_yc);

    connect(m_view.btn_sequence_forwarding_yx_start, &QPushButton::clicked, this,
            [this]() { startCurrentType(PointType::YX); });
    connect(m_view.btn_sequence_forwarding_yc_start, &QPushButton::clicked, this,
            [this]() { startCurrentType(PointType::YC); });
    connect(m_view.btn_sequence_forwarding_manual_session, &QPushButton::clicked, this,
            [this]() {
        if (isManualSessionActive())
            requestFinishManualSession();
        else
            startManualSession();
    });
    const auto pauseOrResume = [this]() {
        if (!m_engine)
            return;
        if (m_engine->isPaused()) {
            m_engine->resume();
            if (m_engine->isPaused()) {
                const QString reason = !m_engine->isServerRunning()
                    ? QStringLiteral("IEC 61850 Server 未启动")
                    : !m_engine->isLinkReady()
                    ? QStringLiteral("所需 Client 尚未连接")
                    : QStringLiteral("当前目标 IED 或 Reference 尚未就绪");
                setStatusText(m_activePointType,
                              QStringLiteral("无法继续：%1。").arg(reason));
            }
        } else {
            m_engine->pause();
        }
        updateActionButtons();
    };
    connect(m_view.btn_sequence_forwarding_yx_pause, &QPushButton::clicked, this, pauseOrResume);
    connect(m_view.btn_sequence_forwarding_yc_pause, &QPushButton::clicked, this, pauseOrResume);
    const auto stop = [this]() {
        if (m_engine)
            m_engine->stop();
    };
    connect(m_view.btn_sequence_forwarding_yx_stop, &QPushButton::clicked, this, stop);
    connect(m_view.btn_sequence_forwarding_yc_stop, &QPushButton::clicked, this, stop);
    connect(m_view.tbw_sequence_forwarding_yx, &QTableWidget::itemChanged,
            this, &SequenceForwardingController::updateActionButtons);
    connect(m_view.tbw_sequence_forwarding_yc, &QTableWidget::itemChanged,
            this, &SequenceForwardingController::updateActionButtons);
    connect(m_view.chk_sequence_forwarding_yx_failures_only, &QCheckBox::toggled, this,
            [this](bool) { refilterTable(m_view.tbw_sequence_forwarding_yx); });
    connect(m_view.chk_sequence_forwarding_yc_failures_only, &QCheckBox::toggled, this,
            [this](bool) { refilterTable(m_view.tbw_sequence_forwarding_yc); });
    connect(m_view.spb_sequence_forwarding_interval,
            QOverload<int>::of(&QSpinBox::valueChanged), this,
            [this](int value) {
                const QSignalBlocker blocker(m_view.spb_sequence_forwarding_yc_interval);
                m_view.spb_sequence_forwarding_yc_interval->setValue(value);
                saveConfig();
            });
    connect(m_view.dsb_sequence_forwarding_yc_offset,
            QOverload<double>::of(&QDoubleSpinBox::valueChanged), this,
            [this](double value) {
                saveConfig();
                // 共享参数改变后立即重算手动值，避免首发值和后续步进使用不同偏移量。
                resetManualYcValues(value);
            });
    connect(m_view.spb_sequence_forwarding_retry,
            QOverload<int>::of(&QSpinBox::valueChanged), this,
            [this](int value) {
                const QSignalBlocker blocker(m_view.spb_sequence_forwarding_yc_retry);
                m_view.spb_sequence_forwarding_yc_retry->setValue(value);
                saveConfig();
            });
    connect(m_view.spb_sequence_forwarding_yc_interval,
            QOverload<int>::of(&QSpinBox::valueChanged), this,
            [this](int value) {
                const QSignalBlocker blocker(m_view.spb_sequence_forwarding_interval);
                m_view.spb_sequence_forwarding_interval->setValue(value);
                saveConfig();
            });
    connect(m_view.spb_sequence_forwarding_yc_retry,
            QOverload<int>::of(&QSpinBox::valueChanged), this,
            [this](int value) {
                const QSignalBlocker blocker(m_view.spb_sequence_forwarding_retry);
                m_view.spb_sequence_forwarding_retry->setValue(value);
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
        publishTransferModeGuidance();
    };
    connect(m_view.rdo_sequence_forwarding_manual, &QRadioButton::toggled, this,
            transferModeChanged);
    connect(m_view.rdo_sequence_forwarding_automatic, &QRadioButton::toggled, this,
            transferModeChanged);

    if (m_engine) {
        connect(m_engine, &SequenceForwardingEngine::pointDispatching, this,
                [this](int queueIndex, const SequenceForwardingItem &item) {
            const int storedQueueIndex = persistedQueueIndex(queueIndex, item.rcdPointId);
            if (storedQueueIndex <= 0
                || !DBManager::instance().markSequenceForwardingPointStarted(
                    m_activeRunId, storedQueueIndex)) {
                m_persistenceFailed = true;
                m_engine->stop(); // 写前标记失败，禁止向协议线程派发。
            }
        });
        connect(m_engine, &SequenceForwardingEngine::pointStarted, this,
                [this](int index, int total, const SequenceForwardingItem &item) {
                    QTableWidget *table = tableForType(m_view, item.pointType);
                    const QVector<int> rows = rowsForRcdPointId(table, item.rcdPointId);
                    for (int row : rows) {
                        setStatusItem(table, row, kColumnExecutionStatus,
                                      QStringLiteral("执行中（%1/%2）").arg(index).arg(total),
                                      StatusTone::Progress);
                    }
                    // 手动双击时保持用户当前视口和选择，避免发送后表格跳动；
                    // 自动任务仍跟随当前执行点，便于观察长队列进度。
                    if (!isManualTransferMode() && !rows.isEmpty()) {
                        table->selectRow(rows.first());
                        table->scrollToItem(table->item(rows.first(), kColumnExecutionStatus),
                                            QAbstractItemView::PositionAtCenter);
                    }
                    setStatusText(item.pointType, QStringLiteral("正在转发：%1（%2/%3）")
                                  .arg(item.pointName).arg(index).arg(total));
                });
        connect(m_engine, &SequenceForwardingEngine::pointBlocked, this,
                [this](int index, int total, const SequenceForwardingItem &item,
                       PointMatchReadiness readiness) {
                    QTableWidget *table = tableForType(m_view, item.pointType);
                    for (int row : rowsForRcdPointId(table, item.rcdPointId))
                        setRuntimeUnavailableReason(table, row, readiness);
                    setStatusText(item.pointType,
                        QStringLiteral("自动转发已暂停：队列第 %1/%2 项，%3，原因：%4。"
                                       "连接恢复后点击“继续”；如需修改选择，请先停止本轮。")
                            .arg(index).arg(total)
                            .arg(forwardingItemContext(item), pointReadinessReason(readiness)));
                });
        connect(m_engine, &SequenceForwardingEngine::pointSkipped, this,
                [this](int index, int total, const SequenceForwardingItem &item,
                       PointMatchReadiness readiness) {
                    setStatusText(item.pointType,
                        QStringLiteral("自动转发已跳过：队列第 %1/%2 项，%3，原因：%4。"
                                       "该点已记为失败，正在继续处理后续点。")
                            .arg(index).arg(total)
                            .arg(forwardingItemContext(item), pointReadinessReason(readiness)));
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
                    const bool manualLinkLost = m_manualDispatchLinkLost;
                    const QString summary = manualLinkLost
                        ? QStringLiteral("目标 IED 通信中断，本次发送已停止并按实际回执收口；连接恢复后可重新双击。")
                        : reason == SequenceForwardingFinishReason::Completed
                        ? (failed > 0
                            ? QStringLiteral("转发完成（含失败点）：%1/%2，成功：%3，失败：%4。"
                                             "不可用或发送失败的点已记录，未阻塞后续点。")
                            : QStringLiteral("转发完成：%1/%2，成功：%3，失败：%4"))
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
                    m_manualDispatchLinkLost = false;
                    updateActionButtons();
                });
        connect(m_engine, &SequenceForwardingEngine::readinessChanged,
                this, [this](bool) { updateActionButtons(); });
        connect(m_engine, &SequenceForwardingEngine::pointReadinessChanged, this, [this]() {
            if (!m_runtimeUnavailableRows.isEmpty())
                m_runtimeReasonRefreshTimer.start();
        });
        connect(m_engine, &SequenceForwardingEngine::stateChanged,
                this, [this](const QString &state) {
            const bool activeManualDispatch = isManualSessionActive()
                && m_activeRunId == m_manualSessionRunId;
            if (state == QStringLiteral("已暂停") && activeManualDispatch) {
                // 手动模式没有继续/停止按钮。目标 IED 在双击与真正派发之间掉线时，
                // 结束本次子操作，不能把整个手动批次留在无出口的暂停状态。
                m_manualDispatchLinkLost = true;
                m_engine->stop();
            }
            updateActionButtons();
        });
    }
    applyTransferMode(PointType::YX);
    applyTransferMode(PointType::YC);
    reset();
}

void SequenceForwardingController::reloadTaskTables()
{
    // 运行队列已是不可变快照；运行中重载页面会掩盖实时状态，留待任务结束后刷新。
    if ((m_engine && m_engine->isRunning()) || isManualSessionActive())
        return;
    m_runtimeReasonRefreshTimer.stop();
    m_runtimeUnavailableRows.clear();
    m_taskRowsByRcdPointId.clear();
    const int projectId = DBManager::instance().isProjectOpen()
        ? DBManager::instance().currentProjectId() : 0;
    if (m_manualValuesProjectId != projectId) {
        m_manualValues.clear();
        m_manualValuesProjectId = projectId;
    }
    m_acceptanceProgress = projectId > 0
        ? DBManager::instance().loadSequenceForwardingAcceptanceProgress(projectId)
        : QHash<int, SequenceForwardingAcceptanceProgress>();
    m_taskRcdPoints.clear();
    m_taskRcdPointList.clear();
    m_taskMasterPoints.clear();
    m_taskPointMappings.clear();
    m_taskMappings.clear();
    m_taskScdByReference.clear();
    m_taskMergedMembers.clear();
    m_taskMasterYxOffset = 0;
    m_taskMasterYcOffset = 0;
    if (projectId > 0) {
        // 两个 Tab 共用同一份不可变工程快照，避免在 GUI 线程重复读取整套工程数据。
        m_taskRcdPointList = DBManager::instance().loadRcdPoints(projectId);
        m_taskMasterPoints = DBManager::instance().loadMasterPoints(projectId);
        m_taskPointMappings = DBManager::instance().loadPointMappings(projectId);
        const auto scdPoints = DBManager::instance().loadScdPoints(projectId);
        const auto mergedMembers = DBManager::instance().loadRcdMergedMembers(projectId);
        const auto importConfig = DBManager::instance().loadPointTableImportConfig(
            projectId, ProjectManager::FT_POINT);
        m_taskMasterYxOffset = masterPointStoredOffset(PointType::YX, importConfig);
        m_taskMasterYcOffset = masterPointStoredOffset(PointType::YC, importConfig);
        for (const auto &rcd : std::as_const(m_taskRcdPointList))
            m_taskRcdPoints.insert(rcd.id, rcd);
        for (const auto &mapping : std::as_const(m_taskPointMappings)) {
            if (mapping.rcdPointId > 0)
                m_taskMappings[mapping.rcdPointId].append(mapping);
        }
        for (const auto &scd : scdPoints)
            m_taskScdByReference.insert(scd.reference, scd);
        for (const auto &member : mergedMembers)
            m_taskMergedMembers[member.rcdPointId].append(member);
    }
    loadConfig();
    reloadTaskTable(m_view.tbw_sequence_forwarding_yx, PointType::YX);
    reloadTaskTable(m_view.tbw_sequence_forwarding_yc, PointType::YC);
    m_loadedProjectId = projectId;
    m_taskTablesLoaded = projectId > 0;
    updateActionButtons();
    // 两张表重建期间会发布“已加载”状态；最后恢复当前方式指引，避免覆盖配置加载结果。
    if (projectId > 0)
        publishTransferModeGuidance();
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
        m_manualSessionInterruptionPending = isManualSessionActive();
        m_engine->stop();
        return; // 在途写入尚未结算时保留 runId 和数据库生命周期。
    }
    if (isManualSessionActive())
        finishManualSession(QStringLiteral("INTERRUPTED"));
    m_resetPending = false;
    m_view.tbw_sequence_forwarding_yx->setRowCount(0);
    m_view.tbw_sequence_forwarding_yc->setRowCount(0);
    setTaskStatistics(PointType::YX, 0, 0, 0);
    setTaskStatistics(PointType::YC, 0, 0, 0);
    setRunStatistics(PointType::YX, 0, 0);
    setRunStatistics(PointType::YC, 0, 0);
    m_view.chk_sequence_forwarding_yx_failures_only->setChecked(false);
    m_view.chk_sequence_forwarding_yc_failures_only->setChecked(false);
    m_activeRunId = 0;
    m_activeProjectId = 0;
    m_activePointType = PointType::Unknown;
    clearManualSessionState();
    m_persistenceFailed = false;
    m_manualValues.clear();
    m_manualValuesProjectId = 0;
    m_acceptanceProgress.clear();
    m_runtimeReasonRefreshTimer.stop();
    m_runtimeUnavailableRows.clear();
    m_taskRowsByRcdPointId.clear();
    m_advancingManualYcPointId = 0;
    m_loadedProjectId = 0;
    m_taskTablesLoaded = false;
    m_taskRcdPoints.clear();
    m_taskRcdPointList.clear();
    m_taskMasterPoints.clear();
    m_taskPointMappings.clear();
    m_taskMappings.clear();
    m_taskScdByReference.clear();
    m_taskMergedMembers.clear();
    m_taskMasterYxOffset = 0;
    m_taskMasterYcOffset = 0;
    m_manualDispatchLinkLost = false;
    m_manualSessionResultStatuses.clear();
    updateActionButtons();
}

void SequenceForwardingController::setupTable(QTableWidget *table)
{
    table->setColumnCount(15);
    table->setHorizontalHeaderLabels({
        QStringLiteral("选择"), QStringLiteral("主站点号"), QStringLiteral("主站点名"),
        QStringLiteral("RCD点号"), QStringLiteral("RCD点名"),
        QStringLiteral("下次发送值"), QStringLiteral("RCD Reference"),
        QStringLiteral("子信号"), QStringLiteral("61850 Reference"),
        QStringLiteral("IED"), QStringLiteral("映射状态"),
        QStringLiteral("本地模型状态"), QStringLiteral("发送值"),
        QStringLiteral("不可执行原因"),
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
        showTaskContextMenu(table, position);
    });
    connect(table, &QTableWidget::cellDoubleClicked, this,
            [this, table](int row, int column) {
        // 主站点名是操作者识别目标的入口；其他列双击只保留原有查看行为，避免误发。
        if (column != kColumnMasterName)
            return;
        const int pointType = table == m_view.tbw_sequence_forwarding_yx
            ? PointType::YX : PointType::YC;
        // 双击只作为已开始手动批次中的单点操作，自动模式不能隐式创建手动运行。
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
        // 自动任务运行中保持画面稳定；手动批次的快照已固定，过滤仅改变可见行，
        // 不会改变转发范围，因此必须允许操作者继续查找点位。
        if (m_engine && m_engine->isRunning() && !isManualSessionActive())
            return;
        const QString filter = text.trimmed();
        if (filter.isEmpty())
            m_columnFilters[table].remove(column);
        else
            m_columnFilters[table].insert(column, filter);
        refilterTable(table);
    });
    // Reference 面向协议排障，业务人员默认只看点号、点名和映射结果。
    table->setColumnHidden(kColumnRcdReference, true);
    table->setColumnHidden(kColumnScdReference, true);
}

void SequenceForwardingController::clearTaskFilters(QTableWidget *table,
                                                    QCheckBox *failuresOnly)
{
    if (!table || !failuresOnly)
        return;
    const QSignalBlocker failuresOnlyBlocker(failuresOnly);
    failuresOnly->setChecked(false);
    m_columnFilters.remove(table);
    if (auto *header = qobject_cast<FilterHeaderView *>(table->horizontalHeader())) {
        const QSignalBlocker headerBlocker(header);
        header->clearFilters();
    }
    refilterTable(table);
}

void SequenceForwardingController::refilterTable(QTableWidget *table)
{
    // 自动任务运行期间保持画面稳定；手动批次允许按显示条件继续定位点位。
    if (m_engine && m_engine->isRunning() && !isManualSessionActive())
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
    const bool failuresOnly = table == m_view.tbw_sequence_forwarding_yx
        ? m_view.chk_sequence_forwarding_yx_failures_only->isChecked()
        : m_view.chk_sequence_forwarding_yc_failures_only->isChecked();
    if (visible && failuresOnly) {
        const auto *status = table->item(row, kColumnExecutionStatus);
        visible = status && QStringList{QStringLiteral("失败"), QStringLiteral("部分完成"),
                                        QStringLiteral("结果未知")}.contains(status->text());
    }
    if (table->isRowHidden(row) == visible)
        table->setRowHidden(row, !visible);
}

void SequenceForwardingController::showTaskContextMenu(QTableWidget *table,
                                                        const QPoint &position)
{
    // 勾选及批量选择只决定自动队列；手动批次固定包含全部可执行点，避免提供无效入口。
    if (!table || isManualTransferMode())
        return;

    const bool running = (m_engine && m_engine->isRunning()) || isManualSessionActive();
    QMenu menu(table);
    QAction *selectAllAction = menu.addAction(QStringLiteral("全选可执行点"));
    QAction *clearAllAction = menu.addAction(QStringLiteral("全不选"));
    selectAllAction->setEnabled(!running);
    clearAllAction->setEnabled(!running);
    connect(selectAllAction, &QAction::triggered, this,
            [this, table]() { setAllExecutableSelected(table, true); });
    connect(clearAllAction, &QAction::triggered, this,
            [this, table]() { setAllExecutableSelected(table, false); });

    menu.exec(table->viewport()->mapToGlobal(position));
}

void SequenceForwardingController::setAllExecutableSelected(QTableWidget *table, bool selected)
{
    if (!table || isManualTransferMode()
        || (m_engine && m_engine->isRunning()) || isManualSessionActive())
        return;

    const QSignalBlocker blocker(table);
    for (int row = 0; row < table->rowCount(); ++row) {
        QTableWidgetItem *selectItem = table->item(row, kColumnSelect);
        if (selectItem && selectItem->data(kRoleExecutable).toBool())
            selectItem->setCheckState(selected ? Qt::Checked : Qt::Unchecked);
    }
    updateActionButtons();
}

void SequenceForwardingController::setTaskTableInteractionLocked(QTableWidget *table, bool locked)
{
    if (!table)
        return;

    const bool selectionEnabled = !locked && !isManualTransferMode();
    const QVariant previousState = table->property(kPropertyTaskInteractionLocked);
    const QVariant previousSelectionState = table->property(kPropertyTaskSelectionEnabled);
    if (previousState.isValid() && previousState.toBool() == locked
        && previousSelectionState.isValid()
        && previousSelectionState.toBool() == selectionEnabled) {
        return;
    }

    // 修改 Item flags 也会触发 itemChanged；屏蔽它，避免状态刷新递归进入本函数。
    const QSignalBlocker blocker(table);
    table->setProperty(kPropertyTaskInteractionLocked, locked);
    table->setProperty(kPropertyTaskSelectionEnabled, selectionEnabled);
    // 运行期间只冻结会改变任务快照的控件，仍允许选行、滚动和复制。
    // NoSelection 会让不可执行点静默返回后看起来像整张表被卡死。
    table->setSelectionMode(QAbstractItemView::ExtendedSelection);
    if (QHeaderView *header = table->horizontalHeader()) {
        // 手动批次依赖过滤定位待发送点；子信号选择独立于批次锁定。
        header->setEnabled(!locked || isManualSessionActive());
    }

    for (int row = 0; row < table->rowCount(); ++row) {
        QTableWidgetItem *selectItem = table->item(row, kColumnSelect);
        if (selectItem) {
            const bool executable = selectItem->data(kRoleExecutable).toBool();
            selectItem->setFlags(!selectionEnabled || !executable
                ? Qt::NoItemFlags
                : Qt::ItemIsEnabled | Qt::ItemIsUserCheckable);
        }
        if (auto *childSignalCombo = qobject_cast<QComboBox *>(
                table->cellWidget(row, kColumnChildSignal))) {
            const bool selectable = childSignalCombo
                ->property(kPropertyMergedChildSelectable).toBool();
            childSignalCombo->setEnabled(selectable);
        }
    }
}

void SequenceForwardingController::reloadTaskTable(QTableWidget *table, int pointType)
{
    // 运行中的 Engine 只消费已固定的快照，不能用数据库重载替换正在展示的任务。
    if ((m_engine && m_engine->isRunning()) || isManualSessionActive())
        return;

    // 重建后需要重新应用当前模式的列和按钮可见性。
    m_appliedTransferModes.remove(pointType);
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
        ? m_view.chk_sequence_forwarding_yx_failures_only
        : m_view.chk_sequence_forwarding_yc_failures_only;
    const QSignalBlocker failuresOnlyBlocker(failuresOnly);
    failuresOnly->setChecked(false);
    setRunStatistics(pointType, 0, 0);
    table->setUpdatesEnabled(false);
    table->blockSignals(true);
    table->setRowCount(0);
    m_taskRowsByRcdPointId[table].clear();

    if (!DBManager::instance().isProjectOpen()) {
        setStatusText(pointType, QStringLiteral("未打开工程。"));
        setTaskStatistics(pointType, 0, 0, 0);
        table->blockSignals(false);
        table->setUpdatesEnabled(updatesEnabled);
        return;
    }

    const int projectId = DBManager::instance().currentProjectId();
    const auto &rcdPoints = m_taskRcdPointList;
    const auto &masterPoints = m_taskMasterPoints;
    const auto &mappings = m_taskPointMappings;
    const auto &rcdById = m_taskRcdPoints;
    const auto &mappingsByRcdPointId = m_taskMappings;
    const auto &scdByReference = m_taskScdByReference;
    const auto &membersByRcdPointId = m_taskMergedMembers;
    const int masterPointOffset = pointType == PointType::YX
        ? m_taskMasterYxOffset : m_taskMasterYcOffset;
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
        bool accepted = false;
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
            accepted = executable
                && m_acceptanceProgress.value(rcd.id).isAccepted(pointType);
            if (accepted)
                executionState = QStringLiteral("已验收");
            if (!executable) {
                if (code == QStringLiteral("UNMAPPED"))
                    ++unmappedCount;
            } else {
                ++executableCount;
            }
        } else {
            // 主站多出的点没有 RCD，仅作参考，明确提示不可执行。
            code = QStringLiteral("RCD_POINT_MISSING");
        }
        const QString unavailableReason = SequenceForwardingPolicy::executabilityReason(code);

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
        if (spec.rcdPointId > 0)
            m_taskRowsByRcdPointId[table][spec.rcdPointId].append(row);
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
            createNextValueCell(table, row, pointType, rcd.id, rcd.pointNo);
        else
            setTextItem(table, row, kColumnConfiguredValue, QStringLiteral("—"));
        setTextItem(table, row, kColumnRcdReference,
                    hasRcd ? rcd.reference : QStringLiteral("—"));
        const auto memberCandidates = membersByRcdPointId.value(rcd.id);
        if (!hasRcd || memberCandidates.isEmpty()) {
            setTextItem(table, row, kColumnChildSignal, QStringLiteral("—"));
        } else if (!mergedChildInUse || memberCandidates.size() == 1) {
            // 直连 RCD 和唯一候选都没有可选项，使用普通单元格即可。大点表若为每行
            // 常驻一个禁用的 QComboBox，会显著增加初始化布局和滚动成本。
            const auto selected = std::find_if(
                memberCandidates.cbegin(), memberCandidates.cend(),
                [](const RcdMergedMemberRecord &member) { return member.selected; });
            const auto &member = selected != memberCandidates.cend()
                ? *selected : memberCandidates.constFirst();
            if (!childTargets.contains(member.reference)) {
                childTargets.insert(member.reference,
                                    findScdPoint(member.reference, scdByReference));
            }
            const auto presentation = childSignalPresentation(
                member, childTargets.value(member.reference));
            setTextItem(table, row, kColumnChildSignal, presentation.text);
            auto *childSignalItem = table->item(row, kColumnChildSignal);
            childSignalItem->setData(Qt::UserRole, member.reference);
            childSignalItem->setToolTip(
                presentation.toolTip
                + (!mergedChildInUse
                       ? QStringLiteral("\n原始 RCD Reference 已匹配 SCD，优先使用直连映射")
                       : QStringLiteral("\n仅有一个子信号，无需选择")));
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
            childSignalCombo->setProperty(kPropertyMergedChildSelectable, true);
            childSignalCombo->setEnabled(true);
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
                      accepted ? StatusTone::Accepted
                               : executable ? StatusTone::Ready : StatusTone::Error,
                      accepted
                          ? (pointType == PointType::YX
                                 ? QStringLiteral("已成功转发过一次分和一次合")
                                 : QStringLiteral("已成功转发过至少一次遥测值"))
                          : executable ? QStringLiteral("已满足转发前置条件")
                                       : reasonToolTip(unavailableReason, code));
        setTextItem(table, row, kColumnSentValue, {});
        SequenceForwardingTable::setReason(
            table, row, unavailableReason,
            executable ? SequenceForwardingTable::ReasonKind::None
                       : SequenceForwardingTable::ReasonKind::StaticUnavailable,
            code);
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

QVector<int> SequenceForwardingController::rowsForRcdPointId(
    QTableWidget *table, int rcdPointId) const
{
    return m_taskRowsByRcdPointId.value(table).value(rcdPointId);
}

void SequenceForwardingController::selectMergedChild(QTableWidget *table, int pointType,
    int projectId, int rcdPointId, QComboBox *combo, int index)
{
    auto &db = DBManager::instance();
    if (!combo || index < 0 || !combo->property(kPropertyMergedChildSelectable).toBool()
        || !m_taskTablesLoaded || m_loadedProjectId != projectId
        || !db.isProjectOpen() || db.currentProjectId() != projectId
        || !m_taskRcdPoints.contains(rcdPointId))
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
    const QString unavailableReason = SequenceForwardingPolicy::executabilityReason(code);
    const bool executable = code.isEmpty();
    const bool accepted = executable
        && m_acceptanceProgress.value(rcdPointId).isAccepted(pointType);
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
                selection->setFlags(executable && !isManualTransferMode()
                                       && !(m_engine && m_engine->isRunning())
                                       ? Qt::ItemIsEnabled | Qt::ItemIsUserCheckable
                                               : Qt::NoItemFlags);
                if (!executable)
                    selection->setCheckState(Qt::Unchecked);
                // 保留勾选和下一次发送值；同一 RCD 的投影行同步，但不动无关行。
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
                    accepted ? QStringLiteral("已验收")
                             : executable ? QStringLiteral("可执行") : QStringLiteral("不可执行"),
                    accepted ? StatusTone::Accepted
                             : executable ? StatusTone::Ready : StatusTone::Error,
                    accepted
                        ? (pointType == PointType::YX
                               ? QStringLiteral("已成功转发过一次分和一次合")
                               : QStringLiteral("已成功转发过至少一次遥测值"))
                        : executable ? QStringLiteral("已满足转发前置条件")
                                     : reasonToolTip(unavailableReason, code));
                SequenceForwardingTable::setReason(
                    table, row, unavailableReason,
                    executable ? SequenceForwardingTable::ReasonKind::None
                               : SequenceForwardingTable::ReasonKind::StaticUnavailable,
                    code);
                table->item(row, kColumnSentValue)->setText({});
                table->item(row, kColumnFinishedAt)->setText({});
                refilterRow(table, row);
            }
            executableCount += selection && selection->data(kRoleExecutable).toBool();
            unmappedCount += table->item(row, kColumnReason)
                ->data(SequenceForwardingTable::ReasonCodeRole).toString()
                == QStringLiteral("UNMAPPED");
        }
    }
    setTaskStatistics(pointType, table->rowCount(), executableCount, unmappedCount);
    if (!isManualSessionActive() && !(m_engine && m_engine->isRunning()))
        setRunStatistics(pointType, qMax(0, m_runSucceededCounts.value(pointType) - int(removedSuccess)),
                         qMax(0, m_runFailedCounts.value(pointType) - int(removedFailure)));
    updateActionButtons();
}

QVariant SequenceForwardingController::manualValueForRow(QTableWidget *table, int row,
                                                          int pointType) const
{
    Q_UNUSED(pointType)
    return m_manualValues.value(rcdPointIdForRow(table, row));
}

void SequenceForwardingController::createNextValueCell(QTableWidget *table, int row,
                                                        int pointType, int rcdPointId,
                                                        int pointNo)
{
    setTextItem(table, row, kColumnConfiguredValue, {});
    if (pointType == PointType::YX) {
        const QVariant savedValue = m_manualValues.value(rcdPointId);
        bool yxValue = false;
        if (SequenceForwardingPolicy::manualYxValue(savedValue, yxValue))
            table->item(row, kColumnConfiguredValue)->setText(
                yxValue ? QStringLiteral("合") : QStringLiteral("分"));
        return;
    }

    QVariant savedValue = m_manualValues.value(rcdPointId);
    double ycValue = 0.0;
    if (!SequenceForwardingPolicy::manualYcValue(savedValue, ycValue)
        && SequenceForwardingPolicy::initialManualYcValue(
               pointNo, m_view.dsb_sequence_forwarding_yc_offset->value(), ycValue)) {
        // 新加载的遥测行直接提供可发送值，用户无需逐点输入即可双击转发。
        savedValue = ycValue;
        m_manualValues.insert(rcdPointId, savedValue);
    }
    if (SequenceForwardingPolicy::manualYcValue(savedValue, ycValue))
        table->item(row, kColumnConfiguredValue)->setText(
            SequenceForwardingPolicy::formatYcValue(ycValue));
}

SequenceForwardingConfig SequenceForwardingController::currentConfig() const
{
    SequenceForwardingConfig config;
    config.sendIntervalMs = m_view.spb_sequence_forwarding_interval->value();
    config.ycValueOffset = m_view.dsb_sequence_forwarding_yc_offset->value();
    config.retryCount = m_view.spb_sequence_forwarding_retry->value();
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
    const QSignalBlocker intervalBlocker(m_view.spb_sequence_forwarding_interval);
    const QSignalBlocker ycIntervalBlocker(m_view.spb_sequence_forwarding_yc_interval);
    const QSignalBlocker ycBlocker(m_view.dsb_sequence_forwarding_yc_offset);
    const QSignalBlocker retryBlocker(m_view.spb_sequence_forwarding_retry);
    const QSignalBlocker ycRetryBlocker(m_view.spb_sequence_forwarding_yc_retry);
    const QSignalBlocker manualBlocker(m_view.rdo_sequence_forwarding_manual);
    const QSignalBlocker autoBlocker(m_view.rdo_sequence_forwarding_automatic);
    m_view.spb_sequence_forwarding_interval->setValue(config.sendIntervalMs);
    m_view.spb_sequence_forwarding_yc_interval->setValue(config.sendIntervalMs);
    m_view.dsb_sequence_forwarding_yc_offset->setValue(config.ycValueOffset);
    m_view.spb_sequence_forwarding_retry->setValue(config.retryCount);
    m_view.spb_sequence_forwarding_yc_retry->setValue(config.retryCount);
    m_view.rdo_sequence_forwarding_manual->setChecked(
        config.transferMode == SequenceForwardingTransferMode::Manual);
    m_view.rdo_sequence_forwarding_automatic->setChecked(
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

void SequenceForwardingController::publishTransferModeGuidance()
{
    if (!isManualTransferMode()) {
        setStatusText(
            PointType::Unknown,
            QStringLiteral(
                "自动转发待开始：请在“遥信转发”或“遥测转发”Tab 勾选可执行点，"
                "再点击当前 Tab 的“开始自动转发”。启动时会逐项检查所选点对应的"
                "目标 IED Client 连接、Reference 与点位可用状态；点级未就绪会记录失败"
                "并自动跳过，不阻塞后续点。"));
        return;
    }
    setStatusText(
        PointType::Unknown,
        QStringLiteral(
            "手动转发待开始：点击“开始手动转发”创建本轮批次；随后双击“主站点名”"
            "逐点发送，遥信发送当前模型值的反值，遥测发送表格中的“下次发送值”。"));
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
    QTableWidget *table = tableForType(m_view, pointType);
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

    return buildItems(pointType, selectedRcdIds, selectedManualValues);
}

QVector<SequenceForwardingItem> SequenceForwardingController::buildItems(
    int pointType, const QSet<int> &rcdPointIds,
    const QHash<int, QVariant> &manualValues) const
{
    QVector<SequenceForwardingItem> snapshot;
    if (rcdPointIds.isEmpty() || !DBManager::instance().isProjectOpen())
        return snapshot;

    for (auto it = m_taskRcdPoints.cbegin(); it != m_taskRcdPoints.cend(); ++it) {
        const RcdPointRecord &rcd = it.value();
        if (rcd.pointType != pointType || !rcdPointIds.contains(rcd.id))
            continue;
        const auto candidates = m_taskMappings.value(rcd.id);
        if (candidates.size() != 1)
            continue;
        const bool mergedChildInUse = usesMergedChild(rcd, m_taskScdByReference);
        const PointMappingRecord mapping = effectiveMapping(
            rcd, candidates.constFirst(), m_taskScdByReference);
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
        item.testValue = manualValues.value(rcd.id);
        snapshot.append(item);
    }
    std::sort(snapshot.begin(), snapshot.end(), [](const SequenceForwardingItem &left,
                                                   const SequenceForwardingItem &right) {
        return left.orderIndex == right.orderIndex
            ? left.rcdPointId < right.rcdPointId : left.orderIndex < right.orderIndex;
    });
    return snapshot;
}

void SequenceForwardingController::startCurrentType(int pointType)
{
    // 手动模式没有多选任务入口，避免隐藏按钮或快捷调用绕过界面约束。
    if (isManualTransferMode())
        return;
    startType(pointType);
}

void SequenceForwardingController::resetManualYcValues(double ycValueOffset)
{
    if (m_engine && m_engine->isRunning())
        return;
    QTableWidget *table = tableForType(m_view, PointType::YC);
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

PointMatchReadiness SequenceForwardingController::singlePointReadiness(
    QTableWidget *table, int row) const
{
    if (!m_engine || !table || row < 0 || row >= table->rowCount())
        return PointMatchReadiness::ReferenceUnavailable;
    const QTableWidgetItem *referenceItem = table->item(row, kColumnRcdReference);
    const bool gatewayAction = referenceItem
        && gatewayNetworkTarget(referenceItem->text()).isValid();
    const QTableWidgetItem *targetItem = table->item(row, kColumnScdReference);
    const QString targetReference = gatewayAction && referenceItem
        ? referenceItem->text().trimmed()
        : targetItem ? targetItem->text().trimmed() : QString();
    const int pointType = table == m_view.tbw_sequence_forwarding_yx
        ? PointType::YX : PointType::YC;
    // 单点入口必须检查当前目标 IED，不能被其他 IED 的在线 association 误放行。
    return targetReference.isEmpty()
        ? PointMatchReadiness::ReferenceUnavailable
        : m_engine->pointReadiness(targetReference, pointType);
}

void SequenceForwardingController::setRuntimeUnavailableReason(
    QTableWidget *table, int row, PointMatchReadiness readiness)
{
    if (!table || readiness == PointMatchReadiness::Ready)
        return;
    SequenceForwardingTable::setReason(
        table, row, pointReadinessReason(readiness),
        SequenceForwardingTable::ReasonKind::RuntimeUnavailable,
        pointReadinessCode(readiness));
    m_runtimeUnavailableRows[table].insert(row);
}

void SequenceForwardingController::refreshRuntimeUnavailableReasons()
{
    if (!m_engine)
        return;
    for (QTableWidget *table : {m_view.tbw_sequence_forwarding_yx,
                                m_view.tbw_sequence_forwarding_yc}) {
        const QSet<int> trackedRows = m_runtimeUnavailableRows.value(table);
        QSet<int> remainingRows;
        for (int row : trackedRows) {
            const QTableWidgetItem *reasonItem = table && row >= 0 && row < table->rowCount()
                ? table->item(row, kColumnReason) : nullptr;
            if (!reasonItem
                || reasonItem->data(SequenceForwardingTable::ReasonKindRole).toInt()
                    != static_cast<int>(SequenceForwardingTable::ReasonKind::RuntimeUnavailable)) {
                continue;
            }
            const PointMatchReadiness readiness = singlePointReadiness(table, row);
            if (readiness == PointMatchReadiness::Ready) {
                SequenceForwardingTable::setReason(
                    table, row, {}, SequenceForwardingTable::ReasonKind::None);
                continue;
            }
            SequenceForwardingTable::setReason(
                table, row, pointReadinessReason(readiness),
                SequenceForwardingTable::ReasonKind::RuntimeUnavailable,
                pointReadinessCode(readiness));
            remainingRows.insert(row);
        }
        if (remainingRows.isEmpty())
            m_runtimeUnavailableRows.remove(table);
        else
            m_runtimeUnavailableRows.insert(table, remainingRows);
    }
}

bool SequenceForwardingController::setManualValueForRow(QTableWidget *table, int pointType,
                                                         int row, const QVariant &value,
                                                         bool updateActions)
{
    const int rcdPointId = rcdPointIdForRow(table, row);
    if (rcdPointId <= 0)
        return false;

    const QSignalBlocker blocker(table);
    if (pointType == PointType::YX) {
        bool yxValue = false;
        if (!SequenceForwardingPolicy::manualYxValue(value, yxValue))
            return false;
        m_manualValues.insert(rcdPointId, yxValue);
        if (QTableWidgetItem *display = table->item(row, kColumnConfiguredValue))
            display->setText(yxValue ? QStringLiteral("合") : QStringLiteral("分"));
    } else {
        double ycValue = 0.0;
        if (!SequenceForwardingPolicy::manualYcValue(value, ycValue))
            return false;
        const QString text = SequenceForwardingPolicy::formatYcValue(ycValue);
        m_manualValues.insert(rcdPointId, ycValue);
        if (QTableWidgetItem *display = table->item(row, kColumnConfiguredValue))
            display->setText(text);
    }
    if (updateActions && !isManualSessionActive())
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
               sentValue, m_view.dsb_sequence_forwarding_yc_offset->value(), nextValue)) {
        return;
    }
    QTableWidget *table = tableForType(m_view, PointType::YC);
    for (int row : rowsForRcdPointId(table, result.item.rcdPointId))
        setManualValueForRow(table, PointType::YC, row, nextValue, false);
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
    QTableWidget *table = tableForType(m_view, PointType::YX);
    for (int row : rowsForRcdPointId(table, result.item.rcdPointId))
        setManualValueForRow(table, PointType::YX, row, currentValue, false);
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
                   m_view.dsb_sequence_forwarding_yc_offset->value(), initialValue)
            && setManualValueForRow(table, pointType, row, initialValue);
    }

    // 遥信只通过双击读取实时值并发反值，不再允许补填一个设置值发送。
    return false;
}

void SequenceForwardingController::startSinglePoint(QTableWidget *table, int pointType, int row,
                                                     bool useInvertedYxValue)
{
    if (!m_engine || !table || row < 0 || row >= table->rowCount())
        return;
    if (!isManualTransferMode()) {
        setStatusText(pointType, QStringLiteral("请先切换到手动转发并开始手动批次。"));
        return;
    }
    if (!isManualSessionActive()) {
        setStatusText(pointType, QStringLiteral("请先点击“开始手动转发”。"));
        return;
    }
    const QTableWidgetItem *selectItem = table->item(row, kColumnSelect);
    if (!selectItem || !selectItem->data(kRoleExecutable).toBool()) {
        QString reason;
        if (const QTableWidgetItem *reasonItem = table->item(row, kColumnReason))
            reason = reasonItem->text().trimmed();
        const QString prefix = QStringLiteral("不可执行：");
        if (reason.startsWith(prefix))
            reason.remove(0, prefix.size());
        if (reason.isEmpty())
            reason = QStringLiteral("该点不具备转发条件");
        setStatusText(pointType, QStringLiteral("无法转发：%1。%2")
                          .arg(reason, pointContext(table, row)));
        return;
    }
    // 运行中先走现有拒绝提示，不能在无法启动时再弹出值输入框。
    if (m_engine->isRunning()) {
        startType(pointType, rcdPointIdForRow(table, row), useInvertedYxValue);
        return;
    }
    const PointMatchReadiness readiness = singlePointReadiness(table, row);
    if (readiness != PointMatchReadiness::Ready) {
        const QString reason = pointReadinessReason(readiness);
        setRuntimeUnavailableReason(table, row, readiness);
        setStatusText(pointType, QStringLiteral("无法转发：%1。%2")
                          .arg(reason, pointContext(table, row)));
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
            // 读值失败不能被稍后到达的连接恢复定时器误清除；它只在再次读值成功后消失。
            m_runtimeUnavailableRows[table].remove(row);
            if (m_runtimeUnavailableRows.value(table).isEmpty())
                m_runtimeUnavailableRows.remove(table);
            SequenceForwardingTable::setReason(
                table, row, QStringLiteral("无法读取当前遥信值"),
                SequenceForwardingTable::ReasonKind::RuntimeUnavailable,
                QStringLiteral("VALUE_UNREADABLE"));
            setStatusText(pointType, QStringLiteral("无法转发：无法读取当前遥信值。%1")
                              .arg(pointContext(table, row)));
            return;
        }
        if (!setManualValueForRow(table, pointType, row, !currentYxValue)) {
            return;
        }
    } else if (!ensureSinglePointManualValue(table, pointType, row)) {
        return;
    }
    const bool advanceManualYc = pointType == PointType::YC && isManualTransferMode();
    const bool started = startType(
        pointType, rcdPointIdForRow(table, row), invertedYx, advanceManualYc,
        invertedYx ? QVariant(currentYxValue) : QVariant());
    if (started) {
        m_runtimeUnavailableRows[table].remove(row);
        if (m_runtimeUnavailableRows.value(table).isEmpty())
            m_runtimeUnavailableRows.remove(table);
    } else if (invertedYx) {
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
    const bool manualSessionDispatch = isManualSessionActive()
        && isManualTransferMode() && onlyRcdPointId > 0;
    QVector<SequenceForwardingItem> snapshot;
    if (manualSessionDispatch) {
        const auto item = m_manualSessionItems.constFind(onlyRcdPointId);
        if (item != m_manualSessionItems.constEnd()) {
            // 批次保留点集合，每次发送重新读取当前子信号；在途 Engine 快照不变。
            snapshot = buildItems(pointType, {onlyRcdPointId}, m_manualValues);
        }
    } else {
        snapshot = buildSnapshot(pointType, &snapshotError, onlyRcdPointId, forceManual);
    }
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
    if (!manualSessionDispatch && !DBManager::instance().saveSequenceForwardingConfig(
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
        setStatusText(pointType,
                      QStringLiteral("无法开始：IEC 61850 Server 或任务快照未就绪。"));
        updateActionButtons();
        return false;
    }
    // 自动任务创建独立运行；手动单点复用“开始手动转发”创建的混合类型批次。
    const int runId = manualSessionDispatch ? m_manualSessionRunId
        : DBManager::instance().beginSequenceForwardingRunWithSnapshot(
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
    if (!manualSessionDispatch)
        setRunStatistics(pointType, 0, 0);
    QSet<int> selectedIds;
    for (const auto &item : snapshot)
        selectedIds.insert(item.rcdPointId);
    if (!manualSessionDispatch) {
        const bool singleManualRun = config.transferMode == SequenceForwardingTransferMode::Manual
            && snapshot.size() == 1;
        SequenceForwardingTable::beginRun(tableForType(m_view, pointType), selectedIds,
                                          singleManualRun);
    }
    m_activeManualAttemptOffset = manualSessionDispatch
        ? m_manualSessionAttemptCountByQueue.value(
              m_manualSessionQueueByRcdPoint.value(onlyRcdPointId))
        : 0;
    m_advancingManualYcPointId = advanceManualYcAfterSuccess
        && config.transferMode == SequenceForwardingTransferMode::Manual
        && pointType == PointType::YC && snapshot.size() == 1
        ? onlyRcdPointId : 0;
    if (!m_engine->start(snapshot, config)) {
        if (!manualSessionDispatch) {
            DBManager::instance().finishSequenceForwardingRun(
                m_activeRunId, QStringLiteral("START_FAILED"), 0, 0, 0);
        }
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
    const bool manualSession = isManualSessionActive();
    const bool paused = m_engine && m_engine->isPaused();
    const bool linkReady = m_engine && m_engine->isLinkReady();
    const bool serverRunning = m_engine && m_engine->isServerRunning();
    const auto checkedSelection = [](QTableWidget *table) {
        bool hasChecked = false;
        bool hasOrdinaryPoint = false;
        for (int row = 0; row < table->rowCount(); ++row) {
            if (table->item(row, kColumnSelect)->checkState() == Qt::Checked
                && table->item(row, kColumnSelect)->data(kRoleExecutable).toBool()) {
                hasChecked = true;
                hasOrdinaryPoint |= !gatewayNetworkTarget(
                    table->item(row, kColumnRcdReference)->text()).isValid();
            }
        }
        return qMakePair(hasChecked, hasOrdinaryPoint);
    };
    const bool automatic = !isManualTransferMode();
    // 手动批次和运行期的按钮状态不依赖勾选项，不再因每个状态单元格变化扫描两张表。
    const auto yxSelection = automatic && !running && !manualSession
        ? checkedSelection(m_view.tbw_sequence_forwarding_yx) : qMakePair(false, false);
    const auto ycSelection = automatic && !running && !manualSession
        ? checkedSelection(m_view.tbw_sequence_forwarding_yc) : qMakePair(false, false);
    m_view.btn_sequence_forwarding_yx_start->setEnabled(automatic && !running
        && yxSelection.first);
    m_view.btn_sequence_forwarding_yc_start->setEnabled(automatic && !running
        && ycSelection.first);
    const auto startTip = [serverRunning, linkReady](const QPair<bool, bool> &selection) {
        if (!selection.first)
            return QStringLiteral("请先勾选至少一个可执行点；右键表格可全选可执行点");
        if (!serverRunning)
            return QStringLiteral("当前 IEC 61850 Server 未启动；点击后可在底栏查看详细原因");
        if (selection.second && !linkReady)
            return QStringLiteral("当前没有 Client 已连接；普通点将记为失败并自动跳过");
        return QStringLiteral("逐点检查目标 IED；不可用点记为失败并自动跳过");
    };
    m_view.btn_sequence_forwarding_yx_start->setToolTip(startTip(yxSelection));
    m_view.btn_sequence_forwarding_yc_start->setToolTip(startTip(ycSelection));
    for (QPushButton *button : {m_view.btn_sequence_forwarding_yx_pause,
                                m_view.btn_sequence_forwarding_yc_pause}) {
        button->setEnabled(running);
        button->setText(paused ? QStringLiteral("继续") : QStringLiteral("暂停"));
    }
    m_view.btn_sequence_forwarding_yx_stop->setEnabled(running);
    m_view.btn_sequence_forwarding_yc_stop->setEnabled(running);
    m_view.btn_sequence_forwarding_manual_session->setVisible(isManualTransferMode());
    m_view.btn_sequence_forwarding_manual_session->setText(manualSession
        ? QStringLiteral("结束转发并生成报告") : QStringLiteral("开始手动转发"));
    m_view.btn_sequence_forwarding_manual_session->setEnabled(
        isManualTransferMode() && !running && DBManager::instance().isProjectOpen());
    m_view.btn_sequence_forwarding_manual_session->setToolTip(manualSession
        ? QStringLiteral("结束本轮手动转发；存在未转发点时将先汇总提示")
        : QStringLiteral("开始记录遥信和遥测双击发送，结束后生成一份综合报告"));
    const bool transferModeLocked = running || manualSession;
    const QString transferModeLockTip = manualSession
        ? QStringLiteral("手动转发批次进行中，结束本轮后才能切换为自动转发")
        : running
        ? QStringLiteral("自动转发任务进行中，停止或完成后才能切换为手动转发")
        : QString();
    for (QRadioButton *button : {m_view.rdo_sequence_forwarding_manual,
                                 m_view.rdo_sequence_forwarding_automatic}) {
        button->setEnabled(!transferModeLocked);
        button->setToolTip(transferModeLockTip);
    }
    for (QCheckBox *filter : {m_view.chk_sequence_forwarding_yx_failures_only,
                              m_view.chk_sequence_forwarding_yc_failures_only}) {
        filter->setEnabled(!running && !manualSession);
    }
    applyTransferMode(PointType::YX);
    applyTransferMode(PointType::YC);
    setTaskTableInteractionLocked(m_view.tbw_sequence_forwarding_yx,
                                  running || manualSession);
    setTaskTableInteractionLocked(m_view.tbw_sequence_forwarding_yc,
                                  running || manualSession);
}

void SequenceForwardingController::updateRowState(const SequenceForwardingResult &result)
{
    SequenceForwardingResultRecord record;
    record.rcdPointId = result.item.rcdPointId;
    record.status = result.status;
    record.sentValue = result.sentValue;
    record.reason = result.reason;
    record.finishedAt = result.finishedAt;
    QTableWidget *table = tableForType(m_view, result.item.pointType);
    const QVector<int> rows = rowsForRcdPointId(table, result.item.rcdPointId);
    for (int row : rows)
        SequenceForwardingTable::applyResultAtRow(table, row, record);
    if (result.status == QLatin1String("COMPLETED"))
        applyAcceptanceStatus(table, result.item.pointType, result.item.rcdPointId);
    const bool manualSessionDispatch = isManualSessionActive()
        && m_activeRunId == m_manualSessionRunId;
    if (manualSessionDispatch) {
        const QString previous = m_manualSessionResultStatuses.value(result.item.rcdPointId);
        if (previous == QLatin1String("COMPLETED"))
            --m_runSucceededCounts[result.item.pointType];
        else if (!previous.isEmpty() && previous != QLatin1String("PENDING"))
            --m_runFailedCounts[result.item.pointType];
        m_manualSessionResultStatuses.insert(result.item.rcdPointId, result.status);
    }
    if (result.status == QLatin1String("COMPLETED"))
        ++m_runSucceededCounts[result.item.pointType];
    else if (result.status != QLatin1String("PENDING"))
        ++m_runFailedCounts[result.item.pointType];
    setRunStatistics(result.item.pointType, m_runSucceededCounts.value(result.item.pointType),
                     m_runFailedCounts.value(result.item.pointType));
}

void SequenceForwardingController::applyAcceptanceStatus(
    QTableWidget *table, int pointType, int rcdPointId)
{
    const auto &progress = isManualSessionActive()
        ? m_manualSessionAcceptanceProgress : m_acceptanceProgress;
    if (!table || rcdPointId <= 0
        || !progress.value(rcdPointId).isAccepted(pointType)) {
        return;
    }
    for (int row : rowsForRcdPointId(table, rcdPointId)) {
        const QTableWidgetItem *selection = table->item(row, kColumnSelect);
        if (!selection || !selection->data(kRoleExecutable).toBool()) {
            continue;
        }
        setStatusItem(table, row, kColumnExecutionStatus, QStringLiteral("已验收"),
                      StatusTone::Accepted,
                      pointType == PointType::YX
                          ? QStringLiteral("本轮成功后，已累计成功转发过一次分和一次合")
                          : QStringLiteral("本轮成功后，已累计成功转发过至少一次遥测值"));
    }
}

void SequenceForwardingController::applyAcceptanceStatuses(
    QTableWidget *table, int pointType, const QSet<int> &excludedRcdIds)
{
    if (!table)
        return;
    for (int row = 0; row < table->rowCount(); ++row) {
        const int rcdPointId = rcdPointIdForRow(table, row);
        const QTableWidgetItem *selection = table->item(row, kColumnSelect);
        if (rcdPointId <= 0 || excludedRcdIds.contains(rcdPointId)
            || !selection || !selection->data(kRoleExecutable).toBool()
            || !m_acceptanceProgress.value(rcdPointId).isAccepted(pointType)) {
            continue;
        }
        setStatusItem(table, row, kColumnExecutionStatus, QStringLiteral("已验收"),
                      StatusTone::Accepted,
                      pointType == PointType::YX
                          ? QStringLiteral("已成功转发过一次分和一次合")
                          : QStringLiteral("已成功转发过至少一次遥测值"));
    }
}

void SequenceForwardingController::persistResult(const SequenceForwardingResult &result)
{
    if (m_activeRunId <= 0 || m_activeProjectId <= 0)
        return;
    SequenceForwardingResultRecord record;
    record.runId = m_activeRunId;
    record.projectId = m_activeProjectId;
    record.queueIndex = persistedQueueIndex(result.queueIndex, result.item.rcdPointId);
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
    if (record.queueIndex <= 0
        || !DBManager::instance().saveSequenceForwardingResult(record)) {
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
    copy.queueIndex = persistedQueueIndex(attempt.queueIndex, attempt.rcdPointId);
    if (isManualSessionActive() && m_activeRunId == m_manualSessionRunId)
        copy.attemptNo += m_activeManualAttemptOffset;
    if (copy.queueIndex <= 0
        || !DBManager::instance().saveSequenceForwardingAttempt(copy)) {
        m_persistenceFailed = true;
        setStatusText(m_activePointType, QStringLiteral("尝试记录保存失败，正在停止任务。"));
        m_engine->stop();
        return;
    }
    if (isManualSessionActive() && m_activeRunId == m_manualSessionRunId) {
        m_manualSessionAttemptCountByQueue[copy.queueIndex] = qMax(
            m_manualSessionAttemptCountByQueue.value(copy.queueIndex), copy.attemptNo);
    }
    if (copy.success) {
        m_acceptanceProgress[copy.rcdPointId].recordSuccessfulAttempt(copy.action, copy.value);
        if (isManualSessionActive() && m_activeRunId == m_manualSessionRunId) {
            m_manualSessionAcceptanceProgress[copy.rcdPointId]
                .recordSuccessfulAttempt(copy.action, copy.value);
        }
    }
}

void SequenceForwardingController::finishActiveRun(int total, int completed, int succeeded, int failed,
                                                    SequenceForwardingFinishReason reason)
{
    if (m_activeRunId <= 0)
        return;
    const int finishedRunId = m_activeRunId;
    const int finishedPointType = m_activePointType;
    const bool manualSessionDispatch = isManualSessionActive()
        && m_activeRunId == m_manualSessionRunId;
    if (manualSessionDispatch) {
        m_activeRunId = 0;
        m_activeProjectId = 0;
        m_activePointType = PointType::Unknown;
        m_activeManualAttemptOffset = 0;
        const bool resetPending = m_resetPending;
        if (m_persistenceFailed) {
            finishManualSession(QStringLiteral("PERSISTENCE_FAILED"));
        } else if (m_manualSessionInterruptionPending || resetPending) {
            finishManualSession(QStringLiteral("INTERRUPTED"));
        }
        if (resetPending) {
            m_resetPending = false;
            reset();
        }
        return;
    }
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
    auto *table = tableForType(m_view, m_activePointType);
    for (auto &record : records) {
        if (record.status == QLatin1String("IN_PROGRESS")) {
            // 收口写库也失败时，仅在页面明确标注未知，不能留下仍在执行的假象。
            record.status = QStringLiteral("UNKNOWN");
            record.reason = QStringLiteral("最终记录保存失败，请核对实际模型状态");
        }
        for (int row : rowsForRcdPointId(table, record.rcdPointId))
            SequenceForwardingTable::applyResultAtRow(table, row, record);
        if (record.status == QLatin1String("COMPLETED"))
            applyAcceptanceStatus(table, m_activePointType, record.rcdPointId);
    }
    const auto summary = SequenceForwardingPolicy::summarizeResults({}, records);
    setRunStatistics(m_activePointType, summary.succeededCount, summary.failedCount);
    refilterTable(table);
    m_activeRunId = 0;
    m_activeProjectId = 0;
    m_activePointType = PointType::Unknown;
    emit reportDataChanged(finishedRunId);
    if (finished && !m_persistenceFailed
        && reason == SequenceForwardingFinishReason::Completed) {
        setStatusText(
            finishedPointType,
            failed > 0
                ? QStringLiteral("自动转发完成（含失败点）：%1/%2，成功：%3，失败：%4。"
                                 "不可用或发送失败点已记录，未阻塞后续点；"
                                 "报告已生成，可在“查看报告”中查看或导出。")
                      .arg(completed).arg(total).arg(succeeded).arg(failed)
                : QStringLiteral("自动转发完成：%1/%2，成功：%3，失败：%4。"
                                 "报告已生成，可在“查看报告”中查看或导出。")
                      .arg(completed).arg(total).arg(succeeded).arg(failed));
        emit automaticRunCompleted(finishedRunId, finishedPointType, total, completed,
                                   succeeded, failed);
    }
    if (m_resetPending)
        reset();
}

void SequenceForwardingController::setStatusText(int pointType, const QString &text)
{
    const QString typeName = pointType == PointType::YX ? QStringLiteral("遥信")
        : pointType == PointType::YC ? QStringLiteral("遥测") : QString();
    const QString source = typeName.isEmpty() ? QStringLiteral("顺序转发")
        : QStringLiteral("顺序转发 · %1").arg(typeName);
    PointMatchStatus::show(
        m_view.operationStatus, QLatin1String(ProjectMode::kSequenceForwarding), source,
        sequenceStatusLevel(text), sequenceStatusSummary(text), sequenceStatusDetail(text));
    // 同时保留表格提示，兼容鼠标悬停和既有自动化测试。
    const auto updateTableTip = [&text](QTableWidget *table) {
        table->setToolTip(text);
        table->setStatusTip(text);
    };
    if (pointType == PointType::YX || pointType == PointType::YC) {
        updateTableTip(tableForType(m_view, pointType));
    } else {
        updateTableTip(m_view.tbw_sequence_forwarding_yx);
        updateTableTip(m_view.tbw_sequence_forwarding_yc);
    }
}

void SequenceForwardingController::setTaskStatistics(int pointType, int total, int executable,
                                                      int unmapped)
{
    if (pointType == PointType::YX) {
        m_view.lbl_sequence_forwarding_yx_total->setText(
            QStringLiteral("遥信总数：%1").arg(total));
        m_view.lbl_sequence_forwarding_yx_executable->setText(
            QStringLiteral("可执行：%1").arg(executable));
        m_view.lbl_sequence_forwarding_yx_unmapped->setText(
            QStringLiteral("未映射：%1").arg(unmapped));
        return;
    }
    m_view.lbl_sequence_forwarding_yc_total->setText(
        QStringLiteral("遥测总数：%1").arg(total));
    m_view.lbl_sequence_forwarding_yc_executable->setText(
        QStringLiteral("可执行：%1").arg(executable));
    m_view.lbl_sequence_forwarding_yc_unmapped->setText(
        QStringLiteral("未映射：%1").arg(unmapped));
}

void SequenceForwardingController::setRunStatistics(int pointType, int succeeded, int failed)
{
    m_runSucceededCounts.insert(pointType, succeeded);
    m_runFailedCounts.insert(pointType, failed);
    if (pointType == PointType::YX) {
        m_view.lbl_sequence_forwarding_yx_succeeded->setText(
            QStringLiteral("成功：%1").arg(succeeded));
        m_view.lbl_sequence_forwarding_yx_failed->setText(
            QStringLiteral("异常：%1").arg(failed));
        return;
    }
    m_view.lbl_sequence_forwarding_yc_succeeded->setText(
        QStringLiteral("成功：%1").arg(succeeded));
    m_view.lbl_sequence_forwarding_yc_failed->setText(
        QStringLiteral("异常：%1").arg(failed));
}
