#include "projectdata/pointtypes.h"
#include "masterstationpointmatchcontroller.h"

#include "store/facade/dbmanager.h"
#include "pointmatch/masterstationpointmatch/core/masterstationrowfilter.h"
#include "pointmatch/masterstationpointmatch/core/masterstationmappingpolicy.h"
#include "pointmatch/common/core/projectmode.h"
#include "simulation/ui/simu104controller.h"
#include "simulation/ui/simu61850controller.h"
#include "ui/widgets/filterheaderview.h"
#include "ui/helpers/simuuihelper.h"

#include <QHeaderView>
#include <QMessageBox>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include <QTimer>

namespace {

/// 行定位键：类型放高位、归一化 IOA 放低位。
/// 遥测统一补 0x4000 段偏移（normalize104Ioa），与 RCD 点号派生的引擎索引一致，
/// 仅用于未知 104 点的去重，不参与页面 RCD 行的显示或定位。
quint64 rowKeyImpl(int pointType, int ioa)
{
    return (static_cast<quint64>(static_cast<quint32>(pointType)) << 32)
        | static_cast<quint32>(normalize104Ioa(pointType, ioa));
}

} // namespace

MasterStationPointMatchController::MasterStationPointMatchController(
    const MasterStationPointMatchView &view,
    QWidget *window,
    MasterStationPointMatchEngine *engine,
    Simu104Controller *simu104Controller,
    Simu61850Controller *simu61850Controller)
    : QObject(window)
    , m_view(view)
    , m_window(window)
    , m_engine(engine)
    , m_simu104Controller(simu104Controller)
    , m_simu61850Controller(simu61850Controller)
{
    Q_ASSERT(m_view.tbw_master_station_result);
    Q_ASSERT(m_window);
    Q_ASSERT(m_engine);
    Q_ASSERT(m_simu104Controller);
    Q_ASSERT(m_simu61850Controller);
}

void MasterStationPointMatchController::init()
{
    m_view.cmb_master_station_type->addItems({QStringLiteral("全部"), QStringLiteral("遥信"),
                                   QStringLiteral("遥测"), QStringLiteral("遥控"),
                                   QStringLiteral("遥调")});
    m_view.cmb_master_station_status->addItems({QStringLiteral("全部"), QStringLiteral("模型已更新"),
                                     QStringLiteral("异常"), QStringLiteral("暂停期间收到")});
    m_view.tbw_master_station_result->setColumnCount(12);
    // 列顺序：时间列固定在最后，便于联调时横向对比结果列。
    m_view.tbw_master_station_result->setHorizontalHeaderLabels({
        QStringLiteral("序号"), QStringLiteral("类型"), QStringLiteral("RCD点号"),
        QStringLiteral("RCD点名称"), QStringLiteral("接收值"), QStringLiteral("转换值"),
        QStringLiteral("IED"), QStringLiteral("61850 Reference"),
        QStringLiteral("104品质"), QStringLiteral("状态"), QStringLiteral("说明"),
        QStringLiteral("时间")});
    m_view.tbw_master_station_result->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_view.tbw_master_station_result->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_view.tbw_master_station_result->setAlternatingRowColors(true);
    m_view.tbw_master_station_result->verticalHeader()->setVisible(false);
    m_view.tbw_master_station_result->horizontalHeader()->setStretchLastSection(true);
    // 与 104 主站模拟、61850 装置模拟点表共用同一表头组件：第二行可逐列过滤，
    // 右键菜单提供隐藏列、显示所有列、显隐过滤行与复制列名。
    auto *filterHeader = new FilterHeaderView(Qt::Horizontal, m_view.tbw_master_station_result);
    m_view.tbw_master_station_result->setHorizontalHeader(filterHeader);
    // 对点结果按任务执行顺序展示，不提供表头排序，避免实时回填时行持续重排。
    filterHeader->setSortIndicatorShown(false);
    m_view.tbw_master_station_result->setSortingEnabled(false);
    connect(filterHeader, &FilterHeaderView::filterTextChanged, this,
            [this](int column, const QString &text) {
        const QString filter = text.trimmed();
        if (filter.isEmpty())
            m_columnFilters.remove(column);
        else
            m_columnFilters.insert(column, filter);
        refilterTable();
    });

    connect(m_view.btn_master_station_start, &QPushButton::clicked,
            this, &MasterStationPointMatchController::onStart);
    connect(m_view.btn_master_station_pause, &QPushButton::clicked,
            this, &MasterStationPointMatchController::onPause);
    connect(m_view.btn_master_station_stop, &QPushButton::clicked,
            this, &MasterStationPointMatchController::onStop);
    connect(m_view.btn_master_station_clear, &QPushButton::clicked,
            this, &MasterStationPointMatchController::onClear);
    // 筛选条件下拉变化时重滤表格已有行（含预填充点表行），保证筛选实时生效。
    connect(m_view.cmb_master_station_type, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MasterStationPointMatchController::refilterTable);
    connect(m_view.cmb_master_station_status, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MasterStationPointMatchController::refilterTable);
    connect(m_engine, &MasterStationPointMatchEngine::pointProcessed,
            this, &MasterStationPointMatchController::onPointProcessed);
    connect(m_engine, &MasterStationPointMatchEngine::stateChanged, this,
            [this](const QString &state) {
        m_view.lbl_master_station_runstatus->setText(QStringLiteral("转发状态：%1").arg(state));
        if (!m_engine->isRunning() && m_runId > 0) {
            DBManager::instance().finishMasterStationPointMatchRun(m_runId,
                state.contains(QStringLiteral("断开"))
                    ? QStringLiteral("CHANNEL_DISCONNECTED")
                    : QStringLiteral("STOPPED"));
            m_runId = 0;
        }
        const bool running = m_engine->isRunning();
        m_view.btn_master_station_start->setEnabled(!running);
        m_view.btn_master_station_pause->setEnabled(running && !m_engine->isWaitingInitialization());
        m_view.btn_master_station_stop->setEnabled(running);
        m_view.btn_master_station_pause->setText(m_engine->isPaused()
            ? QStringLiteral("继续") : QStringLiteral("暂停"));
        const PointMatchStatusLevel level = state == QStringLiteral("运行中")
                || state.contains(QStringLiteral("等待"))
            ? PointMatchStatusLevel::Running
            : state == QStringLiteral("已暂停") || state.contains(QStringLiteral("断开"))
            ? PointMatchStatusLevel::Warning : PointMatchStatusLevel::Ready;
        const QString detail = state.contains(QStringLiteral("等待"))
            ? QStringLiteral("已加载 %1 条可转发映射；收到主站初始化完成标志后，才会放行后续点位。")
                  .arg(m_engine->validMappingCount())
            : state == QStringLiteral("运行中")
            ? QStringLiteral("正在接收 IEC 104 点位并按三表映射更新 IEC 61850 模型；已收到 %1 点，更新 %2 点，异常 %3 点。")
                  .arg(m_receivedCount).arg(m_updatedCount).arg(m_failedCount)
            : state == QStringLiteral("已暂停")
            ? QStringLiteral("暂停期间收到的数据只记录、不转发；点击“继续”后恢复处理新数据。")
            : state.contains(QStringLiteral("断开"))
            ? QStringLiteral("104 或 61850 通道已断开；恢复通道并重新开始前请核对运行记录。")
            : QStringLiteral("本轮不再接收新的转发任务，已有结果仍保留在点表和运行记录中。");
        showOperationStatus(level, QStringLiteral("转发状态：%1").arg(state), detail);
    });

    m_statusTimer = new QTimer(this);
    m_statusTimer->setInterval(1000);
    connect(m_statusTimer, &QTimer::timeout,
            this, &MasterStationPointMatchController::refreshStatus);
    m_statusTimer->start();

    // 列宽自适应节流：单点变化延迟 200ms 合并执行；总召突发（数千点）时
    // 逐点 resizeColumnsToContents 是全表扫描，会冻结 UI，必须合并成少数几次。
    m_resizeTimer = new QTimer(this);
    m_resizeTimer->setSingleShot(true);
    m_resizeTimer->setInterval(200);
    connect(m_resizeTimer, &QTimer::timeout, this, [this]() {
        QTableWidget *table = m_view.tbw_master_station_result;
        resizeTableColumnsToContents(table);
        table->horizontalHeader()->setStretchLastSection(true);
    });
    reset();
}

void MasterStationPointMatchController::reset()
{
    if (m_runId > 0)
        DBManager::instance().finishMasterStationPointMatchRun(m_runId, QStringLiteral("STOPPED"));
    m_runId = 0;
    m_engine->stop();
    m_engine->setMappings({});
    m_receivedCount = 0;
    m_updatedCount = 0;
    m_failedCount = 0;
    m_pausedCount = 0;
    m_pointCount = 0;
    m_rowByMappingId.clear();
    m_rowByTypeIoa.clear();
    m_view.tbw_master_station_result->setRowCount(0);
    m_view.lbl_master_station_runstatus->setText(QStringLiteral("转发状态：未启动"));
    m_view.btn_master_station_start->setEnabled(true);
    m_view.btn_master_station_pause->setEnabled(false);
    m_view.btn_master_station_pause->setText(QStringLiteral("暂停"));
    m_view.btn_master_station_stop->setEnabled(false);
    refreshStatus();
    updateSummary();
}

void MasterStationPointMatchController::reloadMappings()
{
    if (m_engine->isRunning())
        m_engine->stop();
    const int projectId = DBManager::instance().currentProjectId();
    const QVector<PointMappingRecord> mappings = projectId > 0
        ? DBManager::instance().loadPointMappings(projectId)
        : QVector<PointMappingRecord>();
    m_engine->setMappings(mappings);
    const QVector<RcdPointRecord> rcdPoints = projectId > 0
        ? DBManager::instance().loadRcdPoints(projectId)
        : QVector<RcdPointRecord>();
    // 每次开始转发/导入刷新都会重建表格，会话计数必须同步清零，
    // 否则第二轮转发沿用上一轮的收发统计。
    m_receivedCount = 0;
    m_updatedCount = 0;
    m_failedCount = 0;
    m_pausedCount = 0;
    populatePointTable(rcdPoints, mappings);
    // 工程重开后恢复最近一轮点级结果，保证记录可追溯；runId=0 不会重复写库。
    const QVector<MasterStationPointMatchResult> history = projectId > 0
        ? DBManager::instance().loadLatestMasterStationPointMatchResults(projectId)
        : QVector<MasterStationPointMatchResult>();
    for (const MasterStationPointMatchResult &result : history)
        onPointProcessed(result);
}

void MasterStationPointMatchController::handleAllChannelsDisconnected()
{
    m_engine->stop();
    if (m_runId > 0)
        DBManager::instance().finishMasterStationPointMatchRun(m_runId,
                                                        QStringLiteral("CHANNEL_DISCONNECTED"));
    m_runId = 0;
    m_view.lbl_master_station_runstatus->setText(QStringLiteral("转发状态：已停止（通道断开）"));
    showOperationStatus(
        PointMatchStatusLevel::Warning, QStringLiteral("点位转发已停止"),
        QStringLiteral("104 与 61850 通信服务已断开；重新开始前请恢复通道并核对三表映射。"));
}

void MasterStationPointMatchController::onStart()
{
    // 先完成前置检查，启动失败时保留上一轮结果，避免误点开始造成页面数据丢失。
    const int projectId = DBManager::instance().currentProjectId();
    const QVector<PointMappingRecord> mappings = projectId > 0
        ? DBManager::instance().loadPointMappings(projectId)
        : QVector<PointMappingRecord>();
    const QVector<RcdPointRecord> rcdPoints = projectId > 0
        ? DBManager::instance().loadRcdPoints(projectId)
        : QVector<RcdPointRecord>();
    m_engine->setMappings(mappings);
    QString error;
    if (!m_engine->start(&error)) {
        showOperationStatus(
            PointMatchStatusLevel::Warning, QStringLiteral("无法开始主厂站自动对点"),
            QStringLiteral("原因：%1。请检查工程、104/61850 通道和有效三表映射。")
                .arg(error.isEmpty() ? QStringLiteral("前置条件未满足") : error));
        QMessageBox::warning(m_window, QStringLiteral("无法开始主厂站自动对点"), error);
        return;
    }
    m_runId = DBManager::instance().beginMasterStationPointMatchRun(projectId);
    if (m_runId <= 0) {
        m_engine->stop();
        showOperationStatus(
            PointMatchStatusLevel::Error, QStringLiteral("运行记录创建失败"),
            QStringLiteral("点位转发已停止，未进入正式运行；请检查工程数据库是否可写。"));
        QMessageBox::warning(m_window, QStringLiteral("无法开始主厂站自动对点"),
                             QStringLiteral("无法创建运行记录，已停止转发"));
        return;
    }
    m_receivedCount = 0;
    m_updatedCount = 0;
    m_failedCount = 0;
    m_pausedCount = 0;
    populatePointTable(rcdPoints, mappings);
    showOperationStatus(
        PointMatchStatusLevel::Running, QStringLiteral("等待主站初始化完成"),
        QStringLiteral("已创建运行记录，%1 条映射可转发；初始化完成前收到的遥信、遥测不会写入 IEC 61850 模型。")
            .arg(m_engine->validMappingCount()));
    // 客户端不发送总召。启动后先丢弃转发链路中的初始化数据；收到双方约定的
    // C_IC_NA_1 + ACT_TERM + QOI=20 标志后，引擎才放行后续自动对点数据。
}

void MasterStationPointMatchController::onPause()
{
    if (m_engine->isPaused())
        m_engine->resume();
    else
        m_engine->pause();
}

void MasterStationPointMatchController::onStop()
{
    showOperationStatus(PointMatchStatusLevel::Running,
                        QStringLiteral("正在停止点位转发"),
                        QStringLiteral("正在停止接收新任务并保存本轮运行状态。"));
    m_engine->stop();
    if (m_runId > 0)
        DBManager::instance().finishMasterStationPointMatchRun(m_runId, QStringLiteral("STOPPED"));
    m_runId = 0;
}

void MasterStationPointMatchController::onClear()
{
    if (m_engine->isRunning()) {
        showOperationStatus(PointMatchStatusLevel::Warning,
                            QStringLiteral("无法清空运行状态"),
                            QStringLiteral("点位转发仍在运行；请先停止任务，再清空页面运行结果。"));
        QMessageBox::information(m_window, QStringLiteral("清空记录"),
                                 QStringLiteral("请先停止点位转发。"));
        return;
    }
    m_receivedCount = 0;
    m_updatedCount = 0;
    m_failedCount = 0;
    m_pausedCount = 0;
    // 清除运行态而保留 RCD 基准点表，确保“点表 + 最新状态”页面不会变空。
    const int projectId = DBManager::instance().currentProjectId();
    const QVector<RcdPointRecord> rcdPoints = projectId > 0
        ? DBManager::instance().loadRcdPoints(projectId)
        : QVector<RcdPointRecord>();
    const QVector<PointMappingRecord> mappings = projectId > 0
        ? DBManager::instance().loadPointMappings(projectId)
        : QVector<PointMappingRecord>();
    populatePointTable(rcdPoints, mappings);
    showOperationStatus(PointMatchStatusLevel::Ready,
                        QStringLiteral("页面运行状态已清空"),
                        QStringLiteral("RCD 基准点表和映射仍保留，可重新开始点位转发。"));
}

quint64 MasterStationPointMatchController::rowKey(int pointType, int ioa)
{
    return rowKeyImpl(pointType, ioa);
}

void MasterStationPointMatchController::onPointProcessed(const MasterStationPointMatchResult &result)
{
    // UI 更新和持久化使用同一份不可变结果，确保统计、页面和历史记录口径一致。
    const bool liveResult = m_runId > 0;
    if (liveResult)
        DBManager::instance().saveMasterStationPointMatchResult(
            m_runId, DBManager::instance().currentProjectId(), result);
    ++m_receivedCount;
    // PAUSED 单独统计、不并入异常，与状态筛选“异常”的口径保持一致。
    if (result.status == QLatin1String("UPDATED"))
        ++m_updatedCount;
    else if (result.status == QLatin1String("PAUSED"))
        ++m_pausedCount;
    else
        ++m_failedCount;
    updateSummary();

    QTableWidget *table = m_view.tbw_master_station_result;
    // RCD 基准预置行按 mappingId 精确定位。没有 mappingId 的未知/歧义 104 点
    // 以（类型+IOA）只追加一行，后续重复接收刷新该异常行。
    int row = result.mappingId > 0
        ? m_rowByMappingId.value(result.mappingId, -1) : -1;
    if (row < 0)
        row = m_rowByTypeIoa.value(rowKey(result.pointType,
                                          static_cast<int>(result.ioa)), -1);
    if (row < 0) {
        // RCD 基准表中不存在关联的 IOA 才追加异常行，且同一（类型,IOA）只加一行，
        // 后续重复接收刷新该行而不是继续追加。
        row = table->rowCount();
        table->insertRow(row);
        m_rowByTypeIoa.insert(rowKey(result.pointType,
                                     static_cast<int>(result.ioa)), row);
        if (result.mappingId > 0)
            m_rowByMappingId.insert(result.mappingId, row);
    }
    updateResultRow(row, result);
    // 行数据始终刷新，可见性交给当前筛选控制，
    // 避免被过滤的行停留在旧数据、取消筛选后又显示过期内容。
    // 新结果同样必须立即受表头逐列过滤和下拉筛选约束。
    refilterTable();
    const bool visible = !table->isRowHidden(row);
    if (visible) {
        // 选中并滚动到刚处理的点：预填行不一定在表格底部，
        // scrollToBottom 会滚错位置；与站内对点表行为保持一致。
        table->selectRow(row);
        table->scrollToItem(table->item(row, 1), QAbstractItemView::PositionAtCenter);
    }
    if (liveResult) {
        const bool updated = result.status == QLatin1String("UPDATED");
        const QString point = result.pointName.trimmed().isEmpty()
            ? QStringLiteral("IOA %1").arg(result.ioa) : result.pointName;
        const QString target = result.reference.trimmed().isEmpty()
            ? QStringLiteral("目标 Reference：—")
            : QStringLiteral("目标：%1 / %2").arg(result.iedName, result.reference);
        const QString valueDetail = QStringLiteral("IOA：%1；接收值：%2；转换值：%3；%4")
            .arg(result.ioa)
            .arg(result.receivedValue.isEmpty() ? QStringLiteral("—") : result.receivedValue,
                 result.convertedValue.isEmpty() ? QStringLiteral("—") : result.convertedValue,
                 target);
        showOperationStatus(
            updated ? PointMatchStatusLevel::Running : PointMatchStatusLevel::Warning,
            updated ? QStringLiteral("模型已更新：%1").arg(point)
                    : QStringLiteral("点位未转发：%1").arg(point),
            updated ? valueDetail : QStringLiteral("%1；原因：%2")
                .arg(valueDetail, result.reason.isEmpty()
                    ? QStringLiteral("未返回具体原因") : result.reason));
    }
}

void MasterStationPointMatchController::showOperationStatus(
    PointMatchStatusLevel level, const QString &summary, const QString &detail) const
{
    PointMatchStatus::show(
        m_view.operationStatus, QLatin1String(ProjectMode::kMasterStationPointMatch),
        QStringLiteral("主厂站自动对点"), level, summary, detail);
}

void MasterStationPointMatchController::populatePointTable(
    const QVector<RcdPointRecord> &rcdPoints, const QVector<PointMappingRecord> &mappings)
{
    QTableWidget *table = m_view.tbw_master_station_result;
    table->setUpdatesEnabled(false);
    table->setRowCount(0);
    m_rowByMappingId.clear();
    m_rowByTypeIoa.clear();
    m_pointCount = rcdPoints.size();

    // 一个 RCD 点可能关联多条映射。页面仍只保留一个 RCD 行；所有 mappingId
    // 都指向该行，保证收到 104 点后能稳定回填，而不会因主站侧关联重复建行。
    QHash<int, QVector<PointMappingRecord>> mappingsByRcdId;
    for (const PointMappingRecord &mapping : mappings) {
        if (mapping.rcdPointId > 0)
            mappingsByRcdId[mapping.rcdPointId].append(mapping);
    }

    for (const RcdPointRecord &rcdPoint : rcdPoints) {
        const int row = table->rowCount();
        table->insertRow(row);
        const QVector<PointMappingRecord> rcdMappings = mappingsByRcdId.value(rcdPoint.id);
        for (const PointMappingRecord &mapping : rcdMappings) {
            if (mapping.id > 0)
                m_rowByMappingId.insert(mapping.id, row);
        }
        const PointMappingRecord *mapping = rcdMappings.size() == 1
            ? &rcdMappings.constFirst() : nullptr;

        const int commonAddress = m_simu104Controller->asduAddress();
        const bool executable = mapping
            && isMasterStationMappingExecutable(*mapping, commonAddress);
        QString unavailableReason;
        if (rcdMappings.isEmpty())
            unavailableReason = QStringLiteral("RCD点尚未建立三表映射");
        else if (rcdMappings.size() > 1)
            unavailableReason = QStringLiteral("RCD点存在多个映射，无法唯一转发");
        else if (mapping->masterPointId <= 0)
            unavailableReason = QStringLiteral("缺少主站关联");
        else if (mapping->scdPointId <= 0 || mapping->scdReference.trimmed().isEmpty())
            unavailableReason = QStringLiteral("缺少 SCD Reference");
        else if (mapping->rcdPointNo <= 0)
            unavailableReason = QStringLiteral("RCD 点号无效");
        else if (mapping->masterAsdu > 0 && mapping->masterAsdu != commonAddress)
            unavailableReason = QStringLiteral("主站公共地址与当前104通道不一致");
        else if (mapping->rcdPointType != mapping->masterPointType
                 || mapping->scdPointType != mapping->masterPointType)
            unavailableReason = QStringLiteral("主站、RCD与SCD点类型不兼容");
        else if (mapping->masterPointType == PointType::YC && mapping->masterRatio <= 0.0)
            unavailableReason = QStringLiteral("遥测变比无效");
        else
            unavailableReason = QStringLiteral("点类型不受支持或映射已失效");
        const QStringList cells{
            // 页面以 RCD 点表为准，不展示主站 IOA。104 IOA 仅在后台用于映射定位。
            QString::number(row + 1), pointTypeText(rcdPoint.pointType),
            rcdPoint.pointNo > 0 ? QString::number(rcdPoint.pointNo) : QString(),
            rcdPoint.name, QString(), QString(), mapping ? mapping->iedName : QString(),
            mapping ? mapping->scdReference : QString(), QString(),
            executable ? QStringLiteral("待接收") : QStringLiteral("不可转发"),
            executable ? QString() : unavailableReason, QString()};
        for (int column = 0; column < cells.size(); ++column) {
            auto *item = new QTableWidgetItem(cells.at(column));
            item->setData(Qt::UserRole, mapping ? mapping->id : 0);
            item->setData(Qt::UserRole + 1, rcdPoint.id);
            table->setItem(row, column, item);
        }
    }

    table->setUpdatesEnabled(true);
    // 列宽自适应与其他结果表保持一致（含 QSS padding 补偿，防内容截断）。
    resizeTableColumnsToContents(table);
    table->horizontalHeader()->setStretchLastSection(true);
    // 预填充行同样受类型/状态筛选控制（例如“模型已更新”视图应隐藏待接收行）。
    refilterTable();
    updateSummary();
}

void MasterStationPointMatchController::updateResultRow(
    int row, const MasterStationPointMatchResult &result)
{
    QTableWidget *table = m_view.tbw_master_station_result;
    const QStringList cells{
        // 序号统一使用表格行号，映射行与追加的异常行保持同一编号规则。
        QString::number(row + 1),
        pointTypeText(result.pointType), QString(),
        result.pointName, result.receivedValue, result.convertedValue,
        result.iedName, result.reference,
        QStringLiteral("0x%1").arg(result.quality, 2, 16, QLatin1Char('0')).toUpper(),
        statusText(result.status), result.reason,
        result.timestamp.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz"))};
    for (int column = 0; column < cells.size(); ++column) {
        QTableWidgetItem *item = table->item(row, column);
        if (!item) {
            item = new QTableWidgetItem;
            table->setItem(row, column, item);
        }
        // RCD 基准行的点名、IED、Reference 是静态映射信息；实时 104 结果不能覆盖它们。
        // 类型、点号和点名均以 RCD 点表为准，不能被 104 接收侧的主站字段覆盖。
        const bool staticColumn = column == 1 || column == 2 || column == 3
            || column == 6 || column == 7;
        if (!staticColumn || item->text().isEmpty())
            item->setText(cells.at(column));
        item->setData(Qt::UserRole, result.mappingId);
    }
    // 实时结果列（接收值/转换值/时间戳等）内容变宽后需要自适应；
    // 通过节流定时器合并执行，避免总召突发时逐点全表扫描冻结 UI。
    m_resizeTimer->start();
}

void MasterStationPointMatchController::refreshStatus()
{
    // 连接状态由现有两个页面控制器提供，避免创建第二套协议对象。
    const bool connected104 = m_simu104Controller->isClientConnected();
    const bool running61850 = m_simu61850Controller->isServerRunning();
    m_view.lbl_master_station_104status->setText(connected104
        ? QStringLiteral("104 接收：已连接") : QStringLiteral("104 接收：未连接"));
    m_view.lbl_master_station_61850status->setText(running61850
        ? QStringLiteral("61850 服务：运行中") : QStringLiteral("61850 服务：已停止"));
}

void MasterStationPointMatchController::updateSummary()
{
    m_view.lbl_master_station_summary->setText(
        QStringLiteral("点表 %1 点；收到 %2 点，模型已更新 %3 点，异常 %4 点，暂停期间收到 %5 点")
            .arg(m_pointCount).arg(m_receivedCount)
            .arg(m_updatedCount).arg(m_failedCount).arg(m_pausedCount));
}

void MasterStationPointMatchController::refilterTable()
{
    // 类型/状态下拉和 FilterHeaderView 的逐列包含条件叠加生效。
    QTableWidget *table = m_view.tbw_master_station_result;
    for (int row = 0; row < table->rowCount(); ++row) {
        const QTableWidgetItem *typeItem = table->item(row, 1);
        const QTableWidgetItem *statusItem = table->item(row, 9);
        bool visible = matchesRowFilter(
            typeItem ? typeItem->text() : QString(),
            statusItem ? statusItem->text() : QString());
        for (auto it = m_columnFilters.cbegin(); visible && it != m_columnFilters.cend(); ++it) {
            const QTableWidgetItem *item = table->item(row, it.key());
            visible = item && item->text().contains(it.value(), Qt::CaseInsensitive);
        }
        table->setRowHidden(row, !visible);
    }
}

bool MasterStationPointMatchController::matchesRowFilter(const QString &typeText,
                                                  const QString &statusText) const
{
    // 筛选口径抽为模式内纯函数，由 pmg_masterstationrowfilter_test 覆盖。
    return MasterStationRowFilter::rowMatches(m_view.cmb_master_station_type->currentIndex(),
                                       m_view.cmb_master_station_status->currentIndex(),
                                       typeText, statusText);
}

QString MasterStationPointMatchController::pointTypeText(int pointType)
{
    // 统一复用核心层类型名（含遥控/遥调），避免页面各处口径不一致。
    return pointTypeName(pointType);
}

QString MasterStationPointMatchController::statusText(const QString &status)
{
    if (status == QLatin1String("UPDATED"))
        return QStringLiteral("模型已更新");
    if (status == QLatin1String("UNMAPPED"))
        return QStringLiteral("未映射");
    if (status == QLatin1String("AMBIGUOUS"))
        return QStringLiteral("映射歧义");
    if (status == QLatin1String("PAUSED"))
        return QStringLiteral("暂停期间收到");
    if (status == QLatin1String("INVALID_VALUE"))
        return QStringLiteral("数据无效");
    return QStringLiteral("发送失败");
}
