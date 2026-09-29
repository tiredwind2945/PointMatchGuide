#include "stationremotecheckcontroller.h"

#include "pointmatch/stationremotecheck/core/stationremotecheckengine.h"
#include "pointmatch/stationremotecheck/core/stationremotecheckpolicy.h"
#include "pointmatch/common/core/projectmode.h"
#include "pointmatchconfigdialog.h"
#include "store/facade/dbmanager.h"
#include "report/excelreportwriter.h"
#include "ui/widgets/filterheaderview.h"
#include "ui/helpers/simuuihelper.h"

#include <QComboBox>
#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QPushButton>
#include <QProgressBar>
#include <QLabel>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QHeaderView>
#include <QTimer>
#include <QFileDialog>
#include <QFileInfo>
#include <QSettings>
#include <QDir>
#include <QMessageBox>
#include <memory>

StationRemoteCheckController::StationRemoteCheckController(const StationRemoteCheckView &view,
                                                           QWidget *window,
                                           StationRemoteCheckEngine *engine)
    : QObject(window)
    , m_view(view)
    , m_window(window)
    , m_engine(engine)
{
}

void StationRemoteCheckController::init()
{
    m_view.cmb_station_check_scope->addItems(
        {"全部RCD点", "仅自动关联", "仅人工关联", "仅未关联", "仅未测", "仅失败"});
    m_view.cmb_station_check_type->addItems({"全部", "遥信", "遥测", "遥控", "遥调"});

    m_view.tbw_station_check_result->setColumnCount(11);
    m_view.tbw_station_check_result->setHorizontalHeaderLabels(
        {"选择", "RCD点号", "类型", "RCD点名称", "RCD Reference",
         "61850 Reference", "测试值", "实际值", "状态", "误差(%)", "失败原因"});
    m_view.tbw_station_check_result->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_view.tbw_station_check_result->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_view.tbw_station_check_result->setAlternatingRowColors(true);
    m_view.tbw_station_check_result->verticalHeader()->setVisible(false);
    // 与其它点表统一使用双层表头：第二行支持逐列包含过滤，右键可管理列显隐。
    auto *filterHeader = new FilterHeaderView(Qt::Horizontal,
                                               m_view.tbw_station_check_result);
    m_view.tbw_station_check_result->setHorizontalHeader(filterHeader);
    filterHeader->setStretchLastSection(true);
    // 校核表按引擎任务顺序展示，不提供表头排序，保证行与运行中结果稳定对应。
    filterHeader->setSortIndicatorShown(false);
    m_view.tbw_station_check_result->setSortingEnabled(false);
    connect(filterHeader, &FilterHeaderView::filterTextChanged, this,
            [this](int column, const QString &text) {
        const QString filter = text.trimmed();
        if (filter.isEmpty())
            m_columnFilters.remove(column);
        else
            m_columnFilters.insert(column, filter);
        refilterTable();
    });

    m_view.prg_station_check_progress->setRange(0, 100);
    m_view.prg_station_check_progress->setValue(0);

    connect(m_view.btn_station_check_start, &QPushButton::clicked, this, &StationRemoteCheckController::onStart);
    connect(m_view.btn_station_check_stop, &QPushButton::clicked, this, &StationRemoteCheckController::onStop);
    connect(m_view.btn_station_check_pause, &QPushButton::clicked, this, &StationRemoteCheckController::onPause);
    connect(m_view.btn_station_check_config, &QPushButton::clicked, this, &StationRemoteCheckController::onConfig);
    connect(m_view.btn_station_check_export, &QPushButton::clicked, this, &StationRemoteCheckController::onExport);
    connect(m_view.chk_station_check_advanced, &QCheckBox::toggled,
            this, &StationRemoteCheckController::advancedDebugVisibilityRequested);
    connect(m_view.cmb_station_check_scope, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int) { reloadPointTable(); });
    connect(m_view.cmb_station_check_type, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int) { reloadPointTable(); });
    connect(m_view.tbw_station_check_result, &QTableWidget::cellDoubleClicked,
            this, &StationRemoteCheckController::onTableDoubleClicked);
    connect(m_view.tbw_station_check_result, &QTableWidget::itemChanged,
            this, [this](QTableWidgetItem *item) {
        if (m_loadingTable || !item || item->column() != 0
            || (m_engine && m_engine->isRunning())) return;
        const int mappingId = item->data(Qt::UserRole).toInt();
        if (mappingId > 0) {
            if (item->checkState() == Qt::Checked)
                m_selectedMappingIds.insert(mappingId);
            else
                m_selectedMappingIds.remove(mappingId);
        }
        refilterTable();
    });
    connect(m_engine, &StationRemoteCheckEngine::pointStarted,
            this, &StationRemoteCheckController::onPointStarted);
    connect(m_engine, &StationRemoteCheckEngine::pointFinished,
            this, &StationRemoteCheckController::onPointFinished);
    connect(m_engine, &StationRemoteCheckEngine::finished,
            this, &StationRemoteCheckController::onFinished);

    auto *statusTimer = new QTimer(this);
    statusTimer->setInterval(2000);
    connect(statusTimer, &QTimer::timeout, this, &StationRemoteCheckController::refreshLinkStatus);
    statusTimer->start();
    refreshLinkStatus();
    reloadPointTable();
}

void StationRemoteCheckController::reset()
{
    if (m_engine && m_engine->isRunning())
        m_engine->stop();
    m_view.tbw_station_check_result->setRowCount(0);
    m_mappingRows.clear();
    m_selectedMappingIds.clear();
    m_knownMappingIds.clear();
    m_selectionInitialized = false;
    m_finishedCount = 0;
    m_view.prg_station_check_progress->setValue(0);
    m_view.lbl_station_check_current->setText("就绪");
    m_view.lbl_station_check_summary->clear();
    m_view.btn_station_check_start->setEnabled(true);
    m_view.btn_station_check_stop->setEnabled(false);
    m_view.btn_station_check_pause->setText("暂停");
    m_view.btn_station_check_pause->setEnabled(false);
    m_view.cmb_station_check_scope->setEnabled(true);
    m_view.cmb_station_check_type->setEnabled(true);
    refreshLinkStatus();
}

void StationRemoteCheckController::handleAllChannelsDisconnected()
{
    if (m_engine && m_engine->isRunning()) {
        m_engine->stop(PtmFinishReason::ChannelDisconnected);
        return;
    }

    // 即使当前没有运行任务，用户主动断开后也应看到明确的通道状态。
    m_view.btn_station_check_start->setEnabled(true);
    m_view.btn_station_check_stop->setEnabled(false);
    m_view.btn_station_check_pause->setEnabled(false);
    m_view.btn_station_check_pause->setText("暂停");
    m_view.lbl_station_check_current->setText("已停止（通道断开）");
    m_view.lbl_station_check_summary->setText("自动对点已停止：通道已断开");
    showOperationStatus(
        PointMatchStatusLevel::Warning, QStringLiteral("自动对点已停止"),
        QStringLiteral("104 与 61850 通信服务已断开；重新开始前请恢复通道并确认远动装置已接入。"));
}

void StationRemoteCheckController::reloadPointTable()
{
    QTableWidget *table = m_view.tbw_station_check_result;
    m_loadingTable = true;
    table->setRowCount(0);
    m_mappingRows.clear();
    if (!DBManager::instance().isProjectOpen()) {
        m_loadingTable = false;
        return;
    }

    const QStringList scopeKeys = {"", "AUTO", "MANUAL", "UNMAPPED", "UNTESTED", "FAILED"};
    const QString scope = scopeKeys.value(m_view.cmb_station_check_scope->currentIndex());
    const int typeFilter = m_view.cmb_station_check_type->currentIndex();
    const auto mappings = DBManager::instance().loadPointMappings(
        DBManager::instance().currentProjectId());

    QSet<int> loadedMappingIds;
    for (const auto &mapping : mappings)
        if (mapping.id > 0)
            loadedMappingIds.insert(mapping.id);
    m_selectedMappingIds.intersect(loadedMappingIds);

    for (const auto &mapping : mappings) {
        if (!StationRemoteCheckPolicy::matchesScope(mapping, scope)) continue;
        if (scope == "UNTESTED" && mapping.checkStatus != "UNTESTED") continue;
        if (scope == "FAILED" && mapping.checkStatus != "FAIL"
            && mapping.checkStatus != "TIMEOUT") continue;

        // 站内远动校核严格以 RCD 为行基准，页面仅展示 RCD 与 SCD 关联信息。
        const int pointType = mapping.rcdPointType;
        if (typeFilter != 0 && pointType != typeFilter) continue;

        const int row = table->rowCount();
        table->insertRow(row);
        m_mappingRows.insert(mapping.id, row);
        const bool testable = StationRemoteCheckPolicy::hasRcdScdMapping(mapping);
        const auto setTextItem = [table, row](int column, const QString &text) {
            auto item = std::make_unique<QTableWidgetItem>(text);
            table->setItem(row, column, item.release());
        };

        auto selectItem = std::make_unique<QTableWidgetItem>();
        selectItem->setData(Qt::UserRole, mapping.id);
        if (testable) {
            selectItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable);
            const bool newlyLoaded = !m_knownMappingIds.contains(mapping.id);
            const bool selected = !m_selectionInitialized || newlyLoaded
                || m_selectedMappingIds.contains(mapping.id);
            selectItem->setCheckState(selected ? Qt::Checked : Qt::Unchecked);
            if (selected)
                m_selectedMappingIds.insert(mapping.id);
        } else {
            selectItem->setFlags(Qt::NoItemFlags);
            selectItem->setCheckState(Qt::Unchecked);
        }
        table->setItem(row, 0, selectItem.release());

        auto rcdPointNoItem = std::make_unique<QTableWidgetItem>(
            mapping.rcdPointNo > 0 ? QString::number(mapping.rcdPointNo) : QString());
        rcdPointNoItem->setData(Qt::UserRole, mapping.id);
        table->setItem(row, 1, rcdPointNoItem.release());
        setTextItem(2, pointTypeText(pointType));
        setTextItem(3, mapping.rcdPointName);
        setTextItem(4, mapping.rcdReference);
        setTextItem(5, mapping.scdReference);
        setTextItem(6, mapping.testValueSent);
        setTextItem(7, mapping.testValueRecv);

        const QString status = testable ? mapping.checkStatus : QStringLiteral("INVALID");
        auto statusItem = std::make_unique<QTableWidgetItem>(checkStatusText(status));
        applyStatusStyle(statusItem.get(), status);
        table->setItem(row, 8, statusItem.release());
        setTextItem(9, mapping.checkStatus == "UNTESTED" ? QString()
            : QString::number(mapping.testError, 'f', 2));
        setTextItem(10, testable ? mapping.testReason
            : QStringLiteral("缺少有效的RCD点号或RCD与61850点未正确关联"));
    }

    m_knownMappingIds = loadedMappingIds;
    m_selectionInitialized = true;
    m_loadingTable = false;
    resizeTableColumnsToContents(table);
    table->horizontalHeader()->setStretchLastSection(true);
    refilterTable();
    showOperationStatus(
        PointMatchStatusLevel::Ready, QStringLiteral("校核点表已加载"),
        QStringLiteral("当前视图 %1 点，已选择 %2 个可测试点；开始前请确认 104、61850 和远动装置均已就绪。")
            .arg(table->rowCount()).arg(checkedMappingIds().size()));
}

// ================= 控制 =================

void StationRemoteCheckController::onStart()
{
    if (!m_engine || m_engine->isRunning()) return;
    if (!DBManager::instance().isProjectOpen()) {
        showOperationStatus(PointMatchStatusLevel::Warning,
                            QStringLiteral("无法开始自动对点"),
                            QStringLiteral("当前未打开工程；请先新建或打开工程并完成数据导入。"));
        QMessageBox::information(m_window, "自动对点", "请先打开工程！");
        return;
    }
    if (!m_engine->isLinkReady()) {
        showOperationStatus(
            PointMatchStatusLevel::Warning, QStringLiteral("对点链路未就绪"),
            QStringLiteral("104：%1；61850 Server：%2；在线 Client：%3。请依次连接 104、启动 61850，并确认远动装置已接入。")
                .arg(m_engine->link104Connected() ? QStringLiteral("已连接") : QStringLiteral("未连接"))
                .arg(m_engine->serverRunning() ? QStringLiteral("运行中") : QStringLiteral("已停止"))
                .arg(m_engine->serverClientCount()));
        QMessageBox::warning(m_window, "自动对点",
            "对点链路未就绪：\n"
            "1. 请在「通道建立」页面配置并连接 104 通道；\n"
            "2. 请测试并启动 61850 服务；\n"
            "3. 请确认远动装置已经接入。");
        return;
    }
    if (m_engine->serverClientCount() == 0) {
        if (QMessageBox::question(m_window, "自动对点",
                "当前 61850 服务没有在线 Client（远动可能未接入），对点将全部超时。\n仍要继续吗？",
                QMessageBox::Yes | QMessageBox::No) != QMessageBox::Yes) {
            showOperationStatus(
                PointMatchStatusLevel::Warning, QStringLiteral("未开始自动对点"),
                QStringLiteral("IEC 61850 Server 当前没有在线 Client，用户已取消继续；请确认远动装置接入后重试。"));
            return;
        }
    }

    const QVector<int> mappingIds = checkedMappingIds();
    if (mappingIds.isEmpty()) {
        showOperationStatus(
            PointMatchStatusLevel::Warning, QStringLiteral("没有可执行点"),
            QStringLiteral("当前筛选范围内未勾选可测试点；请调整筛选条件并至少勾选一个有效映射点。"));
        QMessageBox::information(m_window, "自动对点", "请至少勾选一个可测试点。");
        return;
    }
    prepareRunUi();
    m_engine->startSelected(DBManager::instance().currentProjectId(), mappingIds,
                            m_view.spb_station_check_testvalue->value());
    showOperationStatus(
        PointMatchStatusLevel::Running, QStringLiteral("自动对点已开始"),
        QStringLiteral("已创建 %1 点任务，测试值 %2；正在等待首个点位执行。")
            .arg(mappingIds.size()).arg(m_view.spb_station_check_testvalue->value()));
}

void StationRemoteCheckController::onStop()
{
    if (m_engine) {
        showOperationStatus(PointMatchStatusLevel::Running,
                            QStringLiteral("正在停止自动对点"),
                            QStringLiteral("已停止调度新点，正在收口当前任务结果。"));
        m_engine->stop();
    }
}

void StationRemoteCheckController::onPause()
{
    if (!m_engine || !m_engine->isRunning()) return;
    if (m_engine->isPaused()) {
        m_engine->resume();
        m_view.btn_station_check_pause->setText("暂停");
        showOperationStatus(PointMatchStatusLevel::Running,
                            QStringLiteral("自动对点已继续"),
                            QStringLiteral("从下一未完成点继续执行。"));
    } else {
        m_engine->pause();
        m_view.btn_station_check_pause->setText("继续");
        showOperationStatus(PointMatchStatusLevel::Warning,
                            QStringLiteral("自动对点已暂停"),
                            QStringLiteral("当前结果予以保留；点击“继续”将从下一未完成点恢复。"));
    }
}

void StationRemoteCheckController::onConfig()
{
    if (!DBManager::instance().isProjectOpen()) {
        QMessageBox::information(m_window, "对点参数", "请先打开工程！");
        return;
    }
    PointMatchConfigDialog dlg(m_window);
    dlg.exec();
}

void StationRemoteCheckController::onExport()
{
    if (m_view.tbw_station_check_result->rowCount() == 0) {
        showOperationStatus(PointMatchStatusLevel::Warning,
                            QStringLiteral("无法导出结果"),
                            QStringLiteral("当前没有对点结果；请先执行自动对点或单点重测。"));
        QMessageBox::information(m_window, "导出结果", "暂无对点结果，请先执行对点。");
        return;
    }
    const QString lastDir = QSettings().value("LastOpenDir", QDir::homePath()).toString();
    const QString savePath = QFileDialog::getSaveFileName(
        m_window, "导出对点结果", lastDir + "/对点结果.xlsx", "Excel文件(*.xlsx)");
    if (savePath.isEmpty()) return;
    ExcelReportWriter::exportDataTable(savePath, m_view.tbw_station_check_result);
    QSettings().setValue("LastOpenDir", QFileInfo(savePath).absolutePath());
    QMessageBox::information(m_window, "导出结果", "对点结果已导出。");
    showOperationStatus(PointMatchStatusLevel::Success,
                        QStringLiteral("对点结果已导出"), savePath);
}

// ================= 进度与结果 =================

void StationRemoteCheckController::onTableDoubleClicked(int row, int)
{
    if (!m_view.tbw_station_check_result->item(row, 1)) return;
    if (m_engine && m_engine->isRunning()) {
        showOperationStatus(PointMatchStatusLevel::Warning,
                            QStringLiteral("无法执行单点重测"),
                            QStringLiteral("批量自动对点仍在运行；请先停止当前任务，再双击目标点。"));
        QMessageBox::information(m_window, "单点重测", "请先停止当前对点，再双击重测单点。");
        return;
    }
    const int mappingId = m_view.tbw_station_check_result->item(row, 1)->data(Qt::UserRole).toInt();
    if (mappingId <= 0) return;
    const QTableWidgetItem *selectItem = m_view.tbw_station_check_result->item(row, 0);
    if (!selectItem || !(selectItem->flags() & Qt::ItemIsEnabled)) {
        showOperationStatus(
            PointMatchStatusLevel::Warning, QStringLiteral("该点不可测试"),
            QStringLiteral("点位“%1”缺少有效的 RCD→SCD 映射；请先检查并修正映射关系。")
                .arg(m_view.tbw_station_check_result->item(row, 3)->text()));
        QMessageBox::information(m_window, "单点重测", "该点缺少有效映射，当前不可测试。");
        return;
    }
    if (!m_engine || !m_engine->isLinkReady()) {
        showOperationStatus(PointMatchStatusLevel::Warning,
                            QStringLiteral("单点重测链路未就绪"),
                            QStringLiteral("请先连接 104 通道、启动 61850 服务并确认远动装置已接入。"));
        QMessageBox::warning(m_window, "单点重测", "对点链路未就绪，请先连接 104 并启动 61850 服务。");
        return;
    }
    if (m_engine->serverClientCount() == 0) {
        showOperationStatus(PointMatchStatusLevel::Warning,
                            QStringLiteral("单点重测无法执行"),
                            QStringLiteral("IEC 61850 Server 当前没有在线 Client；请确认远动装置已接入。"));
        QMessageBox::warning(m_window, "单点重测", "当前没有在线 61850 Client，无法执行单点重测。");
        return;
    }
    if (DBManager::instance().isProjectOpen()) {
        prepareRunUi();
        if (!m_engine->retest(DBManager::instance().currentProjectId(),
                               mappingId, m_view.spb_station_check_testvalue->value())) {
            restoreIdleUi();
            showOperationStatus(
                PointMatchStatusLevel::Error, QStringLiteral("单点重测任务创建失败"),
                QStringLiteral("点位映射可能已变化；请刷新点表并确认工程数据后重试。"));
            QMessageBox::warning(m_window, "单点重测", "无法建立该点的重测任务，请刷新点表后重试。");
        }
    }
}

void StationRemoteCheckController::onPointStarted(int index, int total, const QString &name)
{
    m_view.prg_station_check_progress->setRange(0, total);
    m_view.prg_station_check_progress->setValue(index - 1);

    QString text = QString("[%1/%2] %3").arg(index).arg(total).arg(name);
    if (index > 0 && m_startTime.isValid()) {
        const qint64 elapsedMs = m_startTime.msecsTo(QDateTime::currentDateTime());
        const qint64 remainSec = elapsedMs * (total - index + 1) / qMax(1, index) / 1000;
        text += QString("  剩余约 %1s").arg(remainSec);
    }
    m_view.lbl_station_check_current->setText(text);
    showOperationStatus(PointMatchStatusLevel::Running,
                        QStringLiteral("正在校核 %1").arg(name), text);
}

void StationRemoteCheckController::onPointFinished(const PtmResult &r)
{
    updateResultRow(r);
    m_finishedCount++;
    m_view.prg_station_check_progress->setValue(m_finishedCount);
    const bool passed = r.status == QLatin1String("PASS");
    const QString values = QStringLiteral("发送值：%1；接收值：%2")
        .arg(r.sent.isEmpty() ? QStringLiteral("—") : r.sent,
             r.recv.isEmpty() ? QStringLiteral("—") : r.recv);
    showOperationStatus(
        passed ? PointMatchStatusLevel::Running : PointMatchStatusLevel::Warning,
        passed ? QStringLiteral("点位校核通过：%1").arg(r.name)
               : QStringLiteral("点位校核未通过：%1").arg(r.name),
        passed ? values : QStringLiteral("%1；原因：%2")
            .arg(values, r.reason.isEmpty() ? QStringLiteral("未返回具体原因") : r.reason));
}

void StationRemoteCheckController::onFinished(int total, int pass, int fail, PtmFinishReason reason)
{
    m_view.btn_station_check_start->setEnabled(true);
    m_view.btn_station_check_stop->setEnabled(false);
    m_view.btn_station_check_pause->setText("暂停");
    m_view.btn_station_check_pause->setEnabled(false);
    m_view.cmb_station_check_scope->setEnabled(true);
    m_view.cmb_station_check_type->setEnabled(true);
    switch (reason) {
    case PtmFinishReason::Completed:
        m_view.lbl_station_check_current->setText("完成");
        break;
    case PtmFinishReason::UserStopped:
        m_view.lbl_station_check_current->setText("已停止");
        break;
    case PtmFinishReason::ChannelDisconnected:
        m_view.lbl_station_check_current->setText("已停止（通道断开）");
        break;
    }

    const int executed = pass + fail;
    const int unexecuted = qMax(0, total - executed);
    const double rate = executed > 0 ? 100.0 * pass / executed : 0.0;
    QString elapsed = "—";
    if (m_startTime.isValid()) {
        elapsed = QString::number(m_startTime.secsTo(QDateTime::currentDateTime())) + "s";
    }
    QString summary = QString("计划 %1 点，已执行 %2，通过 %3，失败 %4，未执行 %5，"
                              "已执行通过率 %6%，耗时 %7")
        .arg(total).arg(executed).arg(pass).arg(fail).arg(unexecuted)
        .arg(rate, 0, 'f', 1).arg(elapsed);
    if (reason == PtmFinishReason::UserStopped)
        summary.prepend("任务已停止；");
    else if (reason == PtmFinishReason::ChannelDisconnected)
        summary.prepend("通道断开，任务已停止；");
    m_view.lbl_station_check_summary->setText(summary);
    const PointMatchStatusLevel level = reason == PtmFinishReason::Completed && fail == 0
        ? PointMatchStatusLevel::Success : PointMatchStatusLevel::Warning;
    const QString title = reason == PtmFinishReason::Completed
        ? (fail == 0 ? QStringLiteral("自动对点完成")
                     : QStringLiteral("自动对点完成，存在失败点"))
        : reason == PtmFinishReason::ChannelDisconnected
        ? QStringLiteral("自动对点因通道断开停止")
        : QStringLiteral("自动对点已停止");
    showOperationStatus(level, title, summary);
}

void StationRemoteCheckController::showOperationStatus(
    PointMatchStatusLevel level, const QString &summary, const QString &detail) const
{
    PointMatchStatus::show(
        m_view.operationStatus, QLatin1String(ProjectMode::kStationRemoteCheck),
        QStringLiteral("站内远动校核"), level, summary, detail);
}

void StationRemoteCheckController::prepareRunUi()
{
    m_finishedCount = 0;
    m_view.prg_station_check_progress->setValue(0);
    m_view.lbl_station_check_summary->clear();
    m_startTime = QDateTime::currentDateTime();
    m_view.btn_station_check_start->setEnabled(false);
    m_view.btn_station_check_stop->setEnabled(true);
    m_view.btn_station_check_pause->setText("暂停");
    m_view.btn_station_check_pause->setEnabled(true);
    m_view.cmb_station_check_scope->setEnabled(false);
    m_view.cmb_station_check_type->setEnabled(false);
}

void StationRemoteCheckController::restoreIdleUi()
{
    m_view.btn_station_check_start->setEnabled(true);
    m_view.btn_station_check_stop->setEnabled(false);
    m_view.btn_station_check_pause->setText("暂停");
    m_view.btn_station_check_pause->setEnabled(false);
    m_view.cmb_station_check_scope->setEnabled(true);
    m_view.cmb_station_check_type->setEnabled(true);
}

void StationRemoteCheckController::refreshLinkStatus()
{
    if (!m_engine) return;
    const bool c104 = m_engine->link104Connected();
    const bool srv = m_engine->serverRunning();

    m_view.lbl_header_104->setText(QString("104：%1").arg(c104 ? "已连接" : "未连接"));
    m_view.lbl_header_104->setStyleSheet(c104 ? "color: green; font-weight: bold;" : "color: red;");
    m_view.lbl_header_61850->setText(QString("61850：%1").arg(srv ? "运行中" : "已停止"));
    m_view.lbl_header_61850->setStyleSheet(srv ? "color: green; font-weight: bold;" : "color: red;");
}

void StationRemoteCheckController::updateResultRow(const PtmResult &r)
{
    QTableWidget *table = m_view.tbw_station_check_result;
    const int row = m_mappingRows.value(r.mappingId, -1);
    if (row < 0) return;

    table->item(row, 6)->setText(r.sent);
    table->item(row, 7)->setText(r.recv);
    table->item(row, 8)->setText(checkStatusText(r.status));
    applyStatusStyle(table->item(row, 8), r.status);
    table->item(row, 9)->setText(QString::number(r.error, 'f', 2));
    table->item(row, 10)->setText(r.reason);
    // 结果字段变化后重新应用列过滤；若该行仍可见，再选中并滚动定位。
    refilterTable();
    if (!table->isRowHidden(row))
        table->selectRow(row);

    resizeTableColumnsToContents(table);
    table->horizontalHeader()->setStretchLastSection(true);
    if (!table->isRowHidden(row))
        table->scrollToItem(table->item(row, 1));
}

void StationRemoteCheckController::refilterTable()
{
    QTableWidget *table = m_view.tbw_station_check_result;
    int visibleCount = 0;
    for (int row = 0; row < table->rowCount(); ++row) {
        bool visible = true;
        for (auto it = m_columnFilters.cbegin();
             visible && it != m_columnFilters.cend(); ++it) {
            const QTableWidgetItem *item = table->item(row, it.key());
            visible = item && item->text().contains(it.value(), Qt::CaseInsensitive);
        }
        table->setRowHidden(row, !visible);
        if (visible)
            ++visibleCount;
    }
    if (!m_engine || !m_engine->isRunning()) {
        m_view.lbl_station_check_summary->setText(QString("当前显示 %1 点，已选择 %2 点")
            .arg(visibleCount).arg(checkedMappingIds().size()));
    }
}

QVector<int> StationRemoteCheckController::checkedMappingIds() const
{
    QVector<int> ids;
    const QTableWidget *table = m_view.tbw_station_check_result;
    for (int row = 0; row < table->rowCount(); ++row) {
        const QTableWidgetItem *item = table->item(row, 0);
        if (item && item->checkState() == Qt::Checked)
            ids.append(item->data(Qt::UserRole).toInt());
    }
    return ids;
}

QString StationRemoteCheckController::pointTypeText(int pointType)
{
    switch (pointType) {
    case 1: return QStringLiteral("遥信");
    case 2: return QStringLiteral("遥测");
    case 3: return QStringLiteral("遥控");
    case 4: return QStringLiteral("遥调");
    default: return QStringLiteral("未知");
    }
}

QString StationRemoteCheckController::checkStatusText(const QString &status)
{
    if (status == "PASS") return QStringLiteral("通过");
    if (status == "FAIL") return QStringLiteral("失败");
    if (status == "TIMEOUT") return QStringLiteral("超时");
    if (status == "SKIP") return QStringLiteral("跳过");
    if (status == "INVALID") return QStringLiteral("不可测试");
    return QStringLiteral("待测试");
}

void StationRemoteCheckController::applyStatusStyle(QTableWidgetItem *item, const QString &status)
{
    if (!item) return;
    if (status == "PASS") item->setForeground(Qt::darkGreen);
    else if (status == "TIMEOUT") item->setForeground(Qt::darkYellow);
    else if (status == "FAIL" || status == "INVALID") item->setForeground(Qt::red);
    else item->setForeground(Qt::black);
}
