#include "formalpointmatchcontroller.h"

#include "app/mainwindow.h"
#include "core/dbmanager.h"
#include "core/formalrowfilter.h"
#include "simu104controller.h"
#include "simu61850controller.h"
#include "ui/simuuihelper.h"
#include "ui_mainwindow.h"

#include <QAction>
#include <QHeaderView>
#include <QMenu>
#include <QMessageBox>
#include <QTableWidget>
#include <QTimer>

namespace {

/// 行定位键：类型放高位、归一化 IOA 放低位。
/// 遥测统一补 0x4000 段偏移（normalize104Ioa），与引擎映射索引同一套地址约定，
/// 使“表内存的序号”与“线上收到的含偏移 IOA”能够互相匹配。
quint64 rowKeyImpl(int pointType, int ioa)
{
    return (static_cast<quint64>(static_cast<quint32>(pointType)) << 32)
        | static_cast<quint32>(normalize104Ioa(pointType, ioa));
}

} // namespace

FormalPointMatchController::FormalPointMatchController(Ui::MainWindow *ui,
                                                       MainWindow *window,
                                                       FormalPointMatchEngine *engine)
    : QObject(window), ui(ui), m_window(window), m_engine(engine)
{
    Q_ASSERT(ui);
    Q_ASSERT(m_window);
    Q_ASSERT(m_engine);
}

void FormalPointMatchController::init()
{
    ui->cmb_formal_type->addItems({QStringLiteral("全部"), QStringLiteral("遥信"),
                                   QStringLiteral("遥测"), QStringLiteral("遥控"),
                                   QStringLiteral("遥调")});
    ui->cmb_formal_status->addItems({QStringLiteral("全部"), QStringLiteral("模型已更新"),
                                     QStringLiteral("异常"), QStringLiteral("暂停期间收到")});
    ui->tbw_formal_result->setColumnCount(12);
    // 列顺序：时间列固定在最后，便于联调时横向对比结果列。
    ui->tbw_formal_result->setHorizontalHeaderLabels({
        QStringLiteral("序号"), QStringLiteral("类型"), QStringLiteral("IOA"),
        QStringLiteral("主站点名称"), QStringLiteral("接收值"), QStringLiteral("转换值"),
        QStringLiteral("IED"), QStringLiteral("61850 Reference"),
        QStringLiteral("104品质"), QStringLiteral("状态"), QStringLiteral("说明"),
        QStringLiteral("时间")});
    ui->tbw_formal_result->setSelectionBehavior(QAbstractItemView::SelectRows);
    ui->tbw_formal_result->setEditTriggers(QAbstractItemView::NoEditTriggers);
    ui->tbw_formal_result->setAlternatingRowColors(true);
    ui->tbw_formal_result->verticalHeader()->setVisible(false);
    ui->tbw_formal_result->horizontalHeader()->setStretchLastSection(true);

    // 表头右键菜单：勾选显示/隐藏任意列，便于联调时聚焦关注的列。
    ui->tbw_formal_result->horizontalHeader()->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(ui->tbw_formal_result->horizontalHeader(),
            &QHeaderView::customContextMenuRequested, this, [this](const QPoint &pos) {
        QTableWidget *table = ui->tbw_formal_result;
        QMenu menu(m_window);
        for (int column = 0; column < table->columnCount(); ++column) {
            const QTableWidgetItem *headerItem = table->horizontalHeaderItem(column);
            QAction *action = menu.addAction(headerItem ? headerItem->text() : QString());
            action->setCheckable(true);
            action->setChecked(!table->isColumnHidden(column));
            // 菜单关闭前即时生效；允许全部隐藏（用户自主聚焦），不做强制保留列
            connect(action, &QAction::toggled, table, [table, column](bool visible) {
                table->setColumnHidden(column, !visible);
            });
        }
        menu.exec(table->horizontalHeader()->viewport()->mapToGlobal(pos));
    });

    connect(ui->btn_formal_start, &QPushButton::clicked,
            this, &FormalPointMatchController::onStart);
    connect(ui->btn_formal_pause, &QPushButton::clicked,
            this, &FormalPointMatchController::onPause);
    connect(ui->btn_formal_stop, &QPushButton::clicked,
            this, &FormalPointMatchController::onStop);
    connect(ui->btn_formal_clear, &QPushButton::clicked,
            this, &FormalPointMatchController::onClear);
    // 手动总召：对端为被动型远动时按需拉全量初值（见按钮 tooltip）。
    connect(ui->btn_formal_gi, &QPushButton::clicked,
            this, &FormalPointMatchController::onGeneralInterrogation);
    // 筛选条件下拉变化时重滤表格已有行（含预填充点表行），保证筛选实时生效。
    connect(ui->cmb_formal_type, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &FormalPointMatchController::refilterTable);
    connect(ui->cmb_formal_status, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &FormalPointMatchController::refilterTable);
    connect(m_engine, &FormalPointMatchEngine::pointProcessed,
            this, &FormalPointMatchController::onPointProcessed);
    connect(m_engine, &FormalPointMatchEngine::stateChanged, this,
            [this](const QString &state) {
        ui->lbl_formal_runstatus->setText(QStringLiteral("转发状态：%1").arg(state));
        if (!m_engine->isRunning() && m_runId > 0) {
            DBManager::instance().finishFormalPointMatchRun(m_runId,
                state.contains(QStringLiteral("断开"))
                    ? QStringLiteral("CHANNEL_DISCONNECTED")
                    : QStringLiteral("STOPPED"));
            m_runId = 0;
        }
        const bool running = m_engine->isRunning();
        ui->btn_formal_start->setEnabled(!running);
        ui->btn_formal_pause->setEnabled(running);
        ui->btn_formal_stop->setEnabled(running);
        ui->btn_formal_pause->setText(m_engine->isPaused()
            ? QStringLiteral("继续") : QStringLiteral("暂停"));
    });

    m_statusTimer = new QTimer(this);
    m_statusTimer->setInterval(1000);
    connect(m_statusTimer, &QTimer::timeout,
            this, &FormalPointMatchController::refreshStatus);
    m_statusTimer->start();

    // 列宽自适应节流：单点变化延迟 200ms 合并执行；总召突发（数千点）时
    // 逐点 resizeColumnsToContents 是全表扫描，会冻结 UI，必须合并成少数几次。
    m_resizeTimer = new QTimer(this);
    m_resizeTimer->setSingleShot(true);
    m_resizeTimer->setInterval(200);
    connect(m_resizeTimer, &QTimer::timeout, this, [this]() {
        QTableWidget *table = ui->tbw_formal_result;
        resizeTableColumnsToContents(table);
        table->horizontalHeader()->setStretchLastSection(true);
    });
    reset();
}

void FormalPointMatchController::reset()
{
    if (m_runId > 0)
        DBManager::instance().finishFormalPointMatchRun(m_runId, QStringLiteral("STOPPED"));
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
    ui->tbw_formal_result->setRowCount(0);
    ui->lbl_formal_runstatus->setText(QStringLiteral("转发状态：未启动"));
    ui->btn_formal_start->setEnabled(true);
    ui->btn_formal_pause->setEnabled(false);
    ui->btn_formal_pause->setText(QStringLiteral("暂停"));
    ui->btn_formal_stop->setEnabled(false);
    refreshStatus();
    updateSummary();
}

void FormalPointMatchController::reloadMappings()
{
    if (m_engine->isRunning())
        m_engine->stop();
    const int projectId = m_window->projectId();
    const QVector<PointMappingRecord> mappings = projectId > 0
        ? DBManager::instance().loadPointMappings(projectId)
        : QVector<PointMappingRecord>();
    m_engine->setMappings(mappings);
    const QVector<FormalPointRecord> points = projectId > 0
        ? DBManager::instance().loadFormalPointTable(projectId)
        : QVector<FormalPointRecord>();
    // 每次开始转发/导入刷新都会重建表格，会话计数必须同步清零，
    // 否则第二轮转发沿用上一轮的收发统计。
    m_receivedCount = 0;
    m_updatedCount = 0;
    m_failedCount = 0;
    m_pausedCount = 0;
    populatePointTable(points);
    // 工程重开后恢复最近一轮点级结果，保证记录可追溯；runId=0 不会重复写库。
    const QVector<FormalPointMatchResult> history = projectId > 0
        ? DBManager::instance().loadLatestFormalPointMatchResults(projectId)
        : QVector<FormalPointMatchResult>();
    for (const FormalPointMatchResult &result : history)
        onPointProcessed(result);
}

void FormalPointMatchController::handleAllChannelsDisconnected()
{
    m_engine->stop();
    if (m_runId > 0)
        DBManager::instance().finishFormalPointMatchRun(m_runId,
                                                        QStringLiteral("CHANNEL_DISCONNECTED"));
    m_runId = 0;
    ui->lbl_formal_runstatus->setText(QStringLiteral("转发状态：已停止（通道断开）"));
}

void FormalPointMatchController::onStart()
{
    // 先完成前置检查，启动失败时保留上一轮结果，避免误点开始造成页面数据丢失。
    const int projectId = m_window->projectId();
    const QVector<PointMappingRecord> mappings = projectId > 0
        ? DBManager::instance().loadPointMappings(projectId)
        : QVector<PointMappingRecord>();
    const QVector<FormalPointRecord> points = projectId > 0
        ? DBManager::instance().loadFormalPointTable(projectId)
        : QVector<FormalPointRecord>();
    m_engine->setMappings(mappings);
    QString error;
    if (!m_engine->start(&error)) {
        QMessageBox::warning(m_window, QStringLiteral("无法开始主厂站自动对点"), error);
        return;
    }
    m_runId = DBManager::instance().beginFormalPointMatchRun(projectId);
    if (m_runId <= 0) {
        m_engine->stop();
        QMessageBox::warning(m_window, QStringLiteral("无法开始主厂站自动对点"),
                             QStringLiteral("无法创建运行记录，已停止转发"));
        return;
    }
    m_receivedCount = 0;
    m_updatedCount = 0;
    m_failedCount = 0;
    m_pausedCount = 0;
    populatePointTable(points);
    // 不自动总召：主厂站自动对点由主站程序逐点推送测试值（变化上送），
    // 全量初值仅在对端为被动型远动时才需要，由工具栏“总召”按钮按需拉取。
}

void FormalPointMatchController::onPause()
{
    if (m_engine->isPaused())
        m_engine->resume();
    else
        m_engine->pause();
}

void FormalPointMatchController::onStop()
{
    m_engine->stop();
    if (m_runId > 0)
        DBManager::instance().finishFormalPointMatchRun(m_runId, QStringLiteral("STOPPED"));
    m_runId = 0;
}

void FormalPointMatchController::onGeneralInterrogation()
{
    // 手动总召：向 104 对端拉取全量初值。主厂站自动对点的常规流程由主站
    // 程序逐点推送（变化上送），无需总召；仅对端为被动型远动时按需使用。
    // 数据仍经 yxReceived/ycReceived 进入引擎，与变化上送同一条处理链路。
    if (!m_window->simu104Controller()
        || !m_window->simu104Controller()->sendGeneralInterrogation()) {
        QMessageBox::warning(m_window, QStringLiteral("总召"),
                             QStringLiteral("104 接收通道未连接，无法发起总召。"));
    }
}

void FormalPointMatchController::onClear()
{
    if (m_engine->isRunning()) {
        QMessageBox::information(m_window, QStringLiteral("清空记录"),
                                 QStringLiteral("请先停止点位转发。"));
        return;
    }
    m_receivedCount = 0;
    m_updatedCount = 0;
    m_failedCount = 0;
    m_pausedCount = 0;
    // 清除运行态而保留主站点表基础行，确保“点表 + 最新状态”页面不会变空。
    const int projectId = m_window->projectId();
    populatePointTable(projectId > 0
        ? DBManager::instance().loadFormalPointTable(projectId)
        : QVector<FormalPointRecord>());
}

quint64 FormalPointMatchController::rowKey(int pointType, int ioa)
{
    return rowKeyImpl(pointType, ioa);
}

void FormalPointMatchController::onPointProcessed(const FormalPointMatchResult &result)
{
    // UI 更新和持久化使用同一份不可变结果，确保统计、页面和历史记录口径一致。
    if (m_runId > 0)
        DBManager::instance().saveFormalPointMatchResult(
            m_runId, m_window->projectId(), result);
    ++m_receivedCount;
    // PAUSED 单独统计、不并入异常，与状态筛选“异常”的口径保持一致。
    if (result.status == QLatin1String("UPDATED"))
        ++m_updatedCount;
    else if (result.status == QLatin1String("PAUSED"))
        ++m_pausedCount;
    else
        ++m_failedCount;
    updateSummary();

    QTableWidget *table = ui->tbw_formal_result;
    // 行定位：mappingId 优先（唯一可执行映射的精确路径）；
    // 回退按（类型+归一化IOA）查预填行——未映射/映射歧义/暂停期间的结果
    // 不带 mappingId，但预填表按主站点（类型+IOA）建行，必须能定位回去，
    // 否则每收一次值就追加一行，表格被重复撑大。
    int row = result.mappingId > 0
        ? m_rowByMappingId.value(result.mappingId, -1) : -1;
    if (row < 0)
        row = m_rowByTypeIoa.value(rowKey(result.pointType,
                                          static_cast<int>(result.ioa)), -1);
    if (row < 0) {
        // 主站点表中不存在的 IOA 才追加异常行，且同一（类型,IOA）只加一行，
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
    const bool visible = matchesRowFilter(pointTypeText(result.pointType),
                                          statusText(result.status));
    table->setRowHidden(row, !visible);
    if (visible) {
        // 选中并滚动到刚处理的点：预填行不一定在表格底部，
        // scrollToBottom 会滚错位置；与站内对点表行为保持一致。
        table->selectRow(row);
        table->scrollToItem(table->item(row, 1), QAbstractItemView::PositionAtCenter);
    }
}

void FormalPointMatchController::populatePointTable(
    const QVector<FormalPointRecord> &points)
{
    QTableWidget *table = ui->tbw_formal_result;
    table->setUpdatesEnabled(false);
    table->setRowCount(0);
    m_rowByMappingId.clear();
    m_rowByTypeIoa.clear();
    m_pointCount = points.size();

    for (const FormalPointRecord &point : points) {
        const int row = table->rowCount();
        table->insertRow(row);
        if (point.mappingId > 0)
            m_rowByMappingId.insert(point.mappingId, row);
        // 备用索引：预填行按主站点（类型+归一化IOA）可反查；同键重复（同类型同IOA
        // 的多个主站点）时保留首行。
        const quint64 key = rowKey(point.masterPointType, point.masterIoa);
        if (!m_rowByTypeIoa.contains(key))
            m_rowByTypeIoa.insert(key, row);

        const bool executable = point.mappingCount == 1 && point.mappingId > 0
            && point.rcdPointId > 0 && point.scdPointId > 0
            && point.masterIoa > 0 && !point.scdReference.trimmed().isEmpty()
            && (point.masterPointType == PointType::YX
                || point.masterPointType == PointType::YC)
            && point.scdPointType == point.masterPointType
            && (point.masterPointType != PointType::YC || point.masterRatio > 0.0)
            && (point.mappingStatus.compare(QStringLiteral("AUTO"), Qt::CaseInsensitive) == 0
                || point.mappingStatus.compare(QStringLiteral("MANUAL"), Qt::CaseInsensitive) == 0);
        QString unavailableReason;
        if (point.mappingCount == 0)
            unavailableReason = QStringLiteral("主站点尚未建立三表映射");
        else if (point.mappingCount > 1)
            unavailableReason = QStringLiteral("主站点存在多个映射，无法唯一转发");
        else if (point.rcdPointId <= 0)
            unavailableReason = QStringLiteral("缺少 RCD 关联");
        else if (point.scdPointId <= 0 || point.scdReference.trimmed().isEmpty())
            unavailableReason = QStringLiteral("缺少 SCD Reference");
        else if (point.masterIoa <= 0)
            unavailableReason = QStringLiteral("主站 IOA 无效");
        else if (point.scdPointType != point.masterPointType)
            unavailableReason = QStringLiteral("主站点类型与 SCD 点类型不兼容");
        else if (point.masterPointType == PointType::YC && point.masterRatio <= 0.0)
            unavailableReason = QStringLiteral("遥测变比无效");
        else
            unavailableReason = QStringLiteral("点类型不受支持或映射已失效");
        const QStringList cells{
            QString::number(row + 1), pointTypeText(point.masterPointType),
            point.masterIoa > 0 ? QString::number(point.masterIoa) : QString(),
            point.masterPointName, QString(), QString(), point.iedName,
            point.scdReference, QString(),
            executable ? QStringLiteral("待接收") : QStringLiteral("不可转发"),
            executable ? QString() : unavailableReason, QString()};
        for (int column = 0; column < cells.size(); ++column) {
            auto *item = new QTableWidgetItem(cells.at(column));
            item->setData(Qt::UserRole, point.mappingId);
            item->setData(Qt::UserRole + 1, point.masterPointId);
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

void FormalPointMatchController::updateResultRow(
    int row, const FormalPointMatchResult &result)
{
    QTableWidget *table = ui->tbw_formal_result;
    const QStringList cells{
        // 序号统一使用表格行号，映射行与追加的异常行保持同一编号规则。
        QString::number(row + 1),
        pointTypeText(result.pointType), QString::number(result.ioa),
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
        // 拒绝/暂停结果没有 mappingId 和静态映射字段，不能用空值抹掉预填点名、IED、Reference。
        const bool staticColumn = column == 3 || column == 6 || column == 7;
        if (!staticColumn || !cells.at(column).isEmpty() || item->text().isEmpty())
            item->setText(cells.at(column));
        item->setData(Qt::UserRole, result.mappingId);
    }
    // 实时结果列（接收值/转换值/时间戳等）内容变宽后需要自适应；
    // 通过节流定时器合并执行，避免总召突发时逐点全表扫描冻结 UI。
    m_resizeTimer->start();
}

void FormalPointMatchController::refreshStatus()
{
    // 连接状态由现有两个页面控制器提供，避免创建第二套协议对象。
    const bool connected104 = m_window->simu104Controller()
        && m_window->simu104Controller()->isClientConnected();
    const bool running61850 = m_window->simu61850Controller()
        && m_window->simu61850Controller()->isServerRunning();
    ui->lbl_formal_104status->setText(connected104
        ? QStringLiteral("104 接收：已连接") : QStringLiteral("104 接收：未连接"));
    ui->lbl_formal_61850status->setText(running61850
        ? QStringLiteral("61850 服务：运行中") : QStringLiteral("61850 服务：已停止"));
}

void FormalPointMatchController::updateSummary()
{
    ui->lbl_formal_summary->setText(
        QStringLiteral("点表 %1 点；收到 %2 点，模型已更新 %3 点，异常 %4 点，暂停期间收到 %5 点")
            .arg(m_pointCount).arg(m_receivedCount)
            .arg(m_updatedCount).arg(m_failedCount).arg(m_pausedCount));
}

void FormalPointMatchController::refilterTable()
{
    // 按当前类型/状态筛选刷新全部行的可见性（列1=类型，列9=状态）。
    QTableWidget *table = ui->tbw_formal_result;
    for (int row = 0; row < table->rowCount(); ++row) {
        const QTableWidgetItem *typeItem = table->item(row, 1);
        const QTableWidgetItem *statusItem = table->item(row, 9);
        table->setRowHidden(row, !matchesRowFilter(
            typeItem ? typeItem->text() : QString(),
            statusItem ? statusItem->text() : QString()));
    }
}

bool FormalPointMatchController::matchesRowFilter(const QString &typeText,
                                                  const QString &statusText) const
{
    // 筛选口径抽为纯函数（core/formalrowfilter.h），由 pmg_formalrowfilter_test 覆盖。
    return FormalRowFilter::rowMatches(ui->cmb_formal_type->currentIndex(),
                                       ui->cmb_formal_status->currentIndex(),
                                       typeText, statusText);
}

QString FormalPointMatchController::pointTypeText(int pointType)
{
    // 统一复用核心层类型名（含遥控/遥调），避免页面各处口径不一致。
    return pointTypeName(pointType);
}

QString FormalPointMatchController::statusText(const QString &status)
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
