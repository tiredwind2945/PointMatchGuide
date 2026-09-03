#include "projectdata/pointtypes.h"
#include "reportpagecontroller.h"

#include "ui/context/projectuicontext.h"
#include "pointmatch/stationremotecheck/ui/backendverifycontroller.h"
#include "store/facade/dbmanager.h"
#include "report/excelreportwriter.h"
#include "report/reportpdfwriter.h"
#include "ui/helpers/simuuihelper.h"
#include "pointmatch/common/core/projectmode.h"

#include <QComboBox>
#include <QLineEdit>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QHeaderView>
#include <QFileDialog>
#include <QDoubleSpinBox>
#include <QGroupBox>
#include <QSpinBox>
#include <QFileInfo>
#include <QSettings>
#include <QDir>
#include <QMessageBox>
#include <QSignalBlocker>
#include <QMap>
#include <algorithm>

namespace {

QString sequenceRunStateText(const QString &state)
{
    if (state == QLatin1String("RUNNING"))
        return QStringLiteral("运行中");
    if (state == QLatin1String("COMPLETED"))
        return QStringLiteral("已完成");
    if (state == QLatin1String("COMPLETED_WITH_ERRORS"))
        return QStringLiteral("已完成（含失败）");
    if (state == QLatin1String("MANUALLY_ENDED_INCOMPLETE"))
        return QStringLiteral("手动结束（未完成）");
    if (state == QLatin1String("STOPPED"))
        return QStringLiteral("用户停止");
    if (state == QLatin1String("INTERRUPTED"))
        return QStringLiteral("异常中断");
    if (state == QLatin1String("PERSISTENCE_FAILED"))
        return QStringLiteral("记录保存失败");
    return state;
}

QString sequenceRunPointTypeText(int pointType)
{
    return pointType == PointType::Unknown
        ? QStringLiteral("遥信+遥测") : pointTypeName(pointType);
}

} // namespace

ReportPageController::ReportPageController(const ReportPageView &view,
                                           QWidget *window,
                                           ProjectUiContext *projectContext,
                                           BackendVerifyController *backendController)
    : QObject(window)
    , m_view(view)
    , m_window(window)
    , m_projectContext(projectContext)
    , m_backendController(backendController)
{
    Q_ASSERT(m_projectContext);
}

void ReportPageController::init()
{
    // 类型统计表展示计划与执行口径，避免“总点数”被误解为已执行数。
    m_view.tbw_rpt_typestat->setColumnCount(6);
    m_view.tbw_rpt_typestat->setHorizontalHeaderLabels(
        {"类型", "可测试", "已执行", "一致", "不一致", "未执行"});
    m_view.tbw_rpt_backend->setColumnCount(6);
    m_view.tbw_rpt_backend->setHorizontalHeaderLabels(
        {"结果", "点名称", "IOA", "后台对象", "后台动作", "后台时间"});
    // 明细表 14 列，含后台验证结果列
    m_view.tbw_rpt_detail->setColumnCount(14);
    m_view.tbw_rpt_detail->setHorizontalHeaderLabels(
        {"状态", "点名称", "IOA", "Reference", "类型", "发送值", "接收值",
         "误差(%)", "原因", "测试时间", "后台结果", "后台对象", "后台动作", "后台时间"});
    for (auto *t : {m_view.tbw_rpt_typestat, m_view.tbw_rpt_backend, m_view.tbw_rpt_detail}) {
        t->setSelectionBehavior(QAbstractItemView::SelectRows);
        t->setEditTriggers(QAbstractItemView::NoEditTriggers);
        t->setAlternatingRowColors(true);
        // 各列统一按内容定宽，末列不随表格剩余空间持续拉伸。
        t->horizontalHeader()->setStretchLastSection(false);
        t->verticalHeader()->setVisible(false);
    }
    m_view.cmb_rpt_status->addItems({"全部状态", "PASS 一致", "FAIL 不一致",
                                  "TIMEOUT 超时", "后台一致", "后台可疑", "后台未找到"});
    m_view.cmb_rpt_type->addItems({"全部类型", "遥信", "遥测", "遥控", "遥调"});
    connect(m_view.le_rpt_filter, &QLineEdit::textChanged,
            this, &ReportPageController::rebuildDetailTable);
    connect(m_view.cmb_rpt_status, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &ReportPageController::rebuildDetailTable);
    connect(m_view.cmb_rpt_type, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &ReportPageController::rebuildDetailTable);
    connect(m_view.btn_rpt_refresh, &QPushButton::clicked,
            this, &ReportPageController::refresh);
    connect(m_view.btn_rpt_export_excel, &QPushButton::clicked,
            this, &ReportPageController::onExportExcel);
    connect(m_view.btn_rpt_export_pdf, &QPushButton::clicked,
            this, &ReportPageController::onExportPdf);
    connect(m_view.cmb_rpt_sequence_run, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int) {
                if (ProjectMode::normalize(m_projectContext->projectMode())
                    == QLatin1String(ProjectMode::kSequenceForwarding))
                    refresh();
            });
}

void ReportPageController::reset()
{
    m_data = ReportData();
    m_sequenceRun = SequenceForwardingRunRecord();
    m_sequenceRuns.clear();
    m_sequenceResults.clear();
    m_sequenceAttempts.clear();
    m_view.lbl_rpt_total->setText("0");
    m_view.lbl_rpt_pass->setText("0");
    m_view.lbl_rpt_fail->setText("0");
    m_view.lbl_rpt_rate->setText("—");
    m_view.lbl_rpt_backend->setText("0");
    m_view.lbl_rpt_info->setText("未生成报告（打开工程并完成对点后查看）");
    m_view.lbl_rpt_summary->clear();
    m_view.tbw_rpt_typestat->setRowCount(0);
    m_view.tbw_rpt_backend->setRowCount(0);
    m_view.tbw_rpt_detail->setRowCount(0);
}

void ReportPageController::refresh()
{
    configureForMode();
    // 未打开工程时显示占位提示
    if (m_projectContext->projectDir().isEmpty() || m_projectContext->projectId() <= 0) {
        reset();
        return;
    }
    if (ProjectMode::normalize(m_projectContext->projectMode())
        == QLatin1String(ProjectMode::kSequenceForwarding)) {
        buildSequenceForwardingReport();
        fillStatCards();
        fillTypeTable();
        fillBackendTable();
        rebuildDetailTable();
        return;
    }
    // 复用后台验证页已导入的告警记录与阈值参数，保证统计口径一致
    QVector<HistoryEvent> events;
    QVector<BackendVerifyResult> backendResults;
    if (m_backendController)
        events = m_backendController->events();
    if (m_backendController)
        backendResults = m_backendController->results();
    m_data = ReportBuilder::build(
        m_projectContext->projectDir(), m_projectContext->projectId(), events,
        m_view.spb_bv_threshold->value(), m_view.spb_bv_window->value(),
        m_projectContext->projectMode(), backendResults);
    fillStatCards(); fillTypeTable(); fillBackendTable(); rebuildDetailTable();
}

void ReportPageController::configureForMode()
{
    const QString mode = ProjectMode::normalize(m_projectContext->projectMode());
    const bool station = mode == QLatin1String(ProjectMode::kStationRemoteCheck);
    const bool masterSim = mode == QLatin1String(ProjectMode::kMasterStationSimulation);
    const bool masterStation = mode == QLatin1String(ProjectMode::kMasterStationPointMatch);
    const bool sequenceForwarding = mode == QLatin1String(ProjectMode::kSequenceForwarding);

    m_view.lbl_rpt_sequence_run->setVisible(sequenceForwarding);
    m_view.cmb_rpt_sequence_run->setVisible(sequenceForwarding);

    m_view.lbl_rpt_title->setText(sequenceForwarding
        ? QStringLiteral("顺序转发执行记录")
        : (masterSim
        ? QStringLiteral("模拟主站预验收报告")
        : (station ? QStringLiteral("站内远动校核验收报告")
                   : QStringLiteral("主厂站自动对点厂站侧执行报告"))));

    m_view.grp_rpt_total->setTitle(sequenceForwarding ? QStringLiteral("任务点数")
                                : (masterSim ? QStringLiteral("已验点数")
                                          : (station ? QStringLiteral("可测试点数")
                                                     : QStringLiteral("处理点数"))));
    m_view.grp_rpt_pass->setTitle(sequenceForwarding ? QStringLiteral("本地更新成功")
                               : (masterSim ? QStringLiteral("确认通过")
                                         : (station ? QStringLiteral("一致")
                                                    : QStringLiteral("P6更新成功"))));
    m_view.grp_rpt_fail->setTitle(sequenceForwarding ? QStringLiteral("本地更新异常")
                               : (masterSim ? QStringLiteral("异常/未通过")
                                         : (station ? QStringLiteral("不一致")
                                                    : QStringLiteral("处理失败"))));
    m_view.grp_rpt_rate->setTitle(station ? QStringLiteral("已执行通过率")
                                       : (sequenceForwarding ? QStringLiteral("本地成功率")
                                                             : QStringLiteral("成功率")));
    m_view.grp_rpt_backend->setVisible(station);
    m_view.w_rpt_right->setVisible(station || sequenceForwarding);
    m_view.lbl_rpt_typestat_title->setText(sequenceForwarding
        ? QStringLiteral("本次运行统计") : QStringLiteral("按类型统计"));
    m_view.lbl_rpt_detail_title->setText(sequenceForwarding
        ? QStringLiteral("逐点执行结果") : QStringLiteral("失败 / 可疑点明细"));
    m_view.lbl_rpt_backend_title->setText(sequenceForwarding
        ? QStringLiteral("写入尝试记录") : QStringLiteral("后台侧验证"));
    m_view.btn_rpt_export_excel->setText(QStringLiteral("导出 EXCEL"));
    // 报告页已按顺序转发列配置明细，PDF 复用统一 ReportData 导出器。
    m_view.btn_rpt_export_pdf->setVisible(true);
    if (station) {
        m_view.tbw_rpt_typestat->setColumnCount(6);
        m_view.tbw_rpt_typestat->setHorizontalHeaderLabels(
            {"类型", "可测试", "已执行", "一致", "不一致", "未执行"});
    } else if (masterStation || sequenceForwarding) {
        m_view.tbw_rpt_typestat->setColumnCount(5);
        m_view.tbw_rpt_typestat->setHorizontalHeaderLabels(sequenceForwarding
            ? QStringList{"类型", "任务点数", "本地更新成功", "本地更新异常", "本地成功率"}
            : QStringList{"类型", "处理数", "更新成功", "处理失败", "成功率"});
    } else {
        m_view.tbw_rpt_typestat->setColumnCount(5);
        m_view.tbw_rpt_typestat->setHorizontalHeaderLabels(
            {"类型", "总点数", "通过", "失败", "通过率"});
    }
    if (sequenceForwarding) {
        m_view.tbw_rpt_detail->setHorizontalHeaderLabels(
            {"结果", "RCD点号", "点名", "61850 Reference", "类型", "发送值",
             "IED", "RCD顺序", "原因", "完成时间", "", "", "", ""});
        for (int column = 0; column < 14; ++column)
            m_view.tbw_rpt_detail->setColumnHidden(column, column >= 10);
    } else if (masterStation) {
        m_view.tbw_rpt_detail->setHorizontalHeaderLabels(
            {"状态", "点名称", "IOA", "类型", "104接收值", "61850转换值",
             "104品质", "IED", "Reference", "处理原因", "点位时间", "", "", ""});
        for (int column = 0; column < 14; ++column)
            m_view.tbw_rpt_detail->setColumnHidden(column, column >= 11);
    } else {
        m_view.tbw_rpt_detail->setHorizontalHeaderLabels(
            {"状态", "点名称", "IOA", "Reference", "类型", "发送值", "接收值",
             "误差(%)", "原因", "测试时间", "后台结果", "后台对象", "后台动作", "后台时间"});
        for (int column = 0; column < 14; ++column)
            m_view.tbw_rpt_detail->setColumnHidden(column, !station && column >= 10);
    }

    QSignalBlocker blocker(m_view.cmb_rpt_status);
    m_view.cmb_rpt_status->clear();
    if (sequenceForwarding) {
        m_view.cmb_rpt_status->addItems({"全部状态", "完成", "失败", "未执行", "结果未知", "部分完成", "执行中"});
    } else if (station) {
        m_view.cmb_rpt_status->addItems({"全部状态", "PASS 一致", "FAIL 不一致",
                                      "TIMEOUT 超时", "后台一致", "后台可疑", "后台未找到"});
    } else if (masterSim) {
        m_view.cmb_rpt_status->addItems({"全部状态", "PASS 确认通过",
                                      "FAIL 异常/未通过", "TIMEOUT 超时"});
    } else {
        m_view.cmb_rpt_status->addItems({"全部状态", "P6更新成功", "发送失败",
                                      "未映射", "映射歧义", "数据无效", "暂停期间收到"});
    }
}

void ReportPageController::buildSequenceForwardingReport()
{
    m_data = ReportData();
    m_sequenceRun = SequenceForwardingRunRecord();
    m_sequenceResults.clear();
    m_sequenceAttempts.clear();
    m_data.mode = QString::fromLatin1(ProjectMode::kSequenceForwarding);
    m_data.title = QStringLiteral("顺序转发执行记录");
    m_data.generatedTime = QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"));

    QSettings info(m_projectContext->projectDir() + QStringLiteral("/project_info.ini"),
                   QSettings::IniFormat);
    m_data.projectName = info.value(QStringLiteral("Info/name")).toString();
    m_data.station = info.value(QStringLiteral("Info/stationName")).toString();
    m_data.createTime = info.value(QStringLiteral("Info/createTime")).toString();
    m_sequenceRuns = DBManager::instance().loadSequenceForwardingRuns(
        m_projectContext->projectId());
    if (m_sequenceRuns.isEmpty()) {
        const QSignalBlocker runBlocker(m_view.cmb_rpt_sequence_run);
        m_view.cmb_rpt_sequence_run->clear();
        return;
    }
    const int requestedRunId = m_view.cmb_rpt_sequence_run->currentData().toInt();
    QSignalBlocker runBlocker(m_view.cmb_rpt_sequence_run);
    m_view.cmb_rpt_sequence_run->clear();
    int selectedIndex = 0;
    for (int index = 0; index < m_sequenceRuns.size(); ++index) {
        const auto &run = m_sequenceRuns.at(index);
        m_view.cmb_rpt_sequence_run->addItem(
            QStringLiteral("%1 #%2 · %3 · %4 · %5")
                .arg(sequenceRunPointTypeText(run.pointType)).arg(run.id)
                .arg(run.startedAt.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")))
                .arg(sequenceForwardingTransferModeName(run.transferMode))
                .arg(sequenceRunStateText(run.state)), run.id);
        if (run.id == requestedRunId)
            selectedIndex = index;
    }
    m_view.cmb_rpt_sequence_run->setCurrentIndex(selectedIndex);
    m_sequenceRun = m_sequenceRuns.at(selectedIndex);
    {
        // 单次运行只含一种点类型，避免保留前一次报告的类型筛选而隐藏全部结果。
        const QSignalBlocker typeBlocker(m_view.cmb_rpt_type);
        m_view.cmb_rpt_type->setCurrentIndex(0);
    }
    m_sequenceResults = DBManager::instance().loadSequenceForwardingResults(m_sequenceRun.id);
    m_sequenceAttempts = DBManager::instance().loadSequenceForwardingAttempts(m_sequenceRun.id);
    m_sequenceRun = SequenceForwardingPolicy::summarizeResults(m_sequenceRun, m_sequenceResults);
    m_data.total = m_sequenceRun.totalCount;
    m_data.executed = m_sequenceRun.processedCount;
    m_data.pass = m_sequenceRun.succeededCount;
    m_data.fail = m_sequenceRun.failedCount;
    m_data.unexecuted = qMax(0, m_data.total - m_data.executed);
    m_data.rate = m_data.executed > 0 ? 100.0 * m_data.pass / m_data.executed : 0.0;
    m_data.runState = sequenceRunStateText(m_sequenceRun.state);
    m_data.runStartTime = m_sequenceRun.startedAt.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
    m_data.runFinishTime = m_sequenceRun.finishedAt.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
    if (m_sequenceRun.startedAt.isValid() && m_sequenceRun.finishedAt.isValid())
        m_data.elapsed = QString::number(m_sequenceRun.startedAt.secsTo(m_sequenceRun.finishedAt))
            + QStringLiteral("s");

    // 手动批次可同时包含遥信和遥测，类型统计必须按逐点快照分别汇总。
    for (int pointType : {PointType::YX, PointType::YC}) {
        QVector<SequenceForwardingResultRecord> typeResults;
        for (const auto &result : m_sequenceResults) {
            if (result.pointType == pointType)
                typeResults.append(result);
        }
        if (typeResults.isEmpty())
            continue;
        SequenceForwardingRunRecord typeRun;
        typeRun.totalCount = typeResults.size();
        typeRun = SequenceForwardingPolicy::summarizeResults(typeRun, typeResults);
        ReportTypeStat typeStat;
        typeStat.type = pointTypeName(pointType);
        typeStat.total = typeRun.totalCount;
        typeStat.executed = typeRun.processedCount;
        typeStat.pass = typeRun.succeededCount;
        typeStat.fail = typeRun.failedCount;
        typeStat.unexecuted = qMax(0, typeRun.totalCount - typeRun.processedCount);
        typeStat.rate = typeRun.processedCount > 0
            ? 100.0 * typeRun.succeededCount / typeRun.processedCount : 0.0;
        m_data.typeStats.append(typeStat);
    }

    for (const auto &result : m_sequenceResults) {
        ReportRow row;
        row.status = result.status;
        row.name = result.pointName;
        row.ioa = result.pointNo;
        row.ref = result.scdReference;
        row.type = pointTypeName(result.pointType);
        row.sent = result.sentValue;
        row.converted = QString::number(result.orderIndex); // 顺序转发页的 RCD 顺序列。
        row.ied = result.iedName;
        const auto attempts = std::count_if(m_sequenceAttempts.cbegin(), m_sequenceAttempts.cend(),
                                            [&result](const SequenceForwardingAttemptRecord &attempt) {
                                                return attempt.queueIndex == result.queueIndex;
                                            });
        row.reason = result.reason;
        if (attempts > 1) {
            const QString retryText = QStringLiteral("共%1次写入尝试").arg(attempts);
            row.reason = row.reason.isEmpty() ? retryText : row.reason + QStringLiteral("；") + retryText;
        }
        row.testTime = result.finishedAt.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
        m_data.rows.append(row);
    }
}

void ReportPageController::fillStatCards()
{
    m_view.lbl_rpt_total->setText(QString::number(m_data.total));
    m_view.lbl_rpt_pass->setText(QString::number(m_data.pass));
    m_view.lbl_rpt_fail->setText(QString::number(m_data.fail));
    m_view.lbl_rpt_rate->setText(m_data.executed > 0
        ? QString("%1%").arg(m_data.rate, 0, 'f', 1) : "—");
    m_view.lbl_rpt_backend->setText(QString::number(m_data.backendPass));
    m_view.grp_rpt_backend->setToolTip(QString("一致 %1，可疑 %2，未找到 %3")
        .arg(m_data.backendPass).arg(m_data.backendSuspect).arg(m_data.backendNotFound));
    QStringList info;
    if (!m_data.projectName.isEmpty()) info << "工程：" + m_data.projectName;
    if (!m_data.station.isEmpty()) info << "变电站：" + m_data.station;
    if (!m_data.createTime.isEmpty()) info << "创建时间：" + m_data.createTime;
    info << "对点模式：" + ProjectMode::displayName(m_data.mode);
    info << "生成时间：" + m_data.generatedTime;
    if (!m_data.elapsed.isEmpty()) info << "对点耗时：" + m_data.elapsed;
    if (m_data.mode == QLatin1String(ProjectMode::kSequenceForwarding)
        && m_sequenceRun.isValid()) {
        info << QStringLiteral("转发类型：") + sequenceRunPointTypeText(m_sequenceRun.pointType);
        info << QStringLiteral("开始：") + m_data.runStartTime;
        if (!m_data.runFinishTime.isEmpty()) info << QStringLiteral("结束：") + m_data.runFinishTime;
        info << QStringLiteral("运行状态：") + m_data.runState;
        info << QStringLiteral("运行编号：%1").arg(m_sequenceRun.id);
    } else if (m_data.mode == QLatin1String(ProjectMode::kMasterStationPointMatch)) {
        if (!m_data.runStartTime.isEmpty()) info << "开始：" + m_data.runStartTime;
        if (!m_data.runFinishTime.isEmpty()) info << "结束：" + m_data.runFinishTime;
        if (!m_data.runState.isEmpty()) info << "运行状态：" + m_data.runState;
    }
    m_view.lbl_rpt_info->setText(info.join("　　"));
}

void ReportPageController::fillTypeTable()
{
    QTableWidget *table = m_view.tbw_rpt_typestat;
    table->setRowCount(0);
    for (const auto &s : m_data.typeStats) {
        const int row = table->rowCount();
        table->insertRow(row);
        table->setItem(row, 0, new QTableWidgetItem(s.type));
        table->setItem(row, 1, new QTableWidgetItem(QString::number(s.total)));
        if (m_data.mode == QLatin1String(ProjectMode::kStationRemoteCheck)) {
            table->setItem(row, 2, new QTableWidgetItem(QString::number(s.executed)));
            table->setItem(row, 3, new QTableWidgetItem(QString::number(s.pass)));
            table->setItem(row, 4, new QTableWidgetItem(QString::number(s.fail)));
            table->setItem(row, 5, new QTableWidgetItem(QString::number(s.unexecuted)));
        } else {
            table->setItem(row, 2, new QTableWidgetItem(QString::number(s.pass)));
            table->setItem(row, 3, new QTableWidgetItem(QString::number(s.fail)));
            table->setItem(row, 4, new QTableWidgetItem(
                s.executed > 0 ? QString("%1%").arg(s.rate, 0, 'f', 1) : "—"));
        }
    }
    resizeTableColumnsToContents(table);
}

void ReportPageController::fillBackendTable()
{
    QTableWidget *table = m_view.tbw_rpt_backend;
    table->setRowCount(0);
    if (m_data.mode == QLatin1String(ProjectMode::kSequenceForwarding)) {
        table->setColumnCount(6);
        table->setHorizontalHeaderLabels(
            {"队列位置", "动作", "测试值", "结果", "开始时间", "原因"});
        for (const auto &attempt : m_sequenceAttempts) {
            const int row = table->rowCount();
            table->insertRow(row);
            table->setItem(row, 0, new QTableWidgetItem(QString::number(attempt.queueIndex)));
            table->setItem(row, 1, new QTableWidgetItem(attempt.action));
            table->setItem(row, 2, new QTableWidgetItem(attempt.value));
            auto *resultItem = new QTableWidgetItem(attempt.success
                ? QStringLiteral("成功") : QStringLiteral("失败"));
            resultItem->setForeground(attempt.success ? Qt::darkGreen : Qt::red);
            table->setItem(row, 3, resultItem);
            table->setItem(row, 4, new QTableWidgetItem(
                attempt.startedAt.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"))));
            table->setItem(row, 5, new QTableWidgetItem(attempt.reason));
        }
        resizeTableColumnsToContents(table);
        return;
    }
    table->setColumnCount(6);
    table->setHorizontalHeaderLabels(
        {"结果", "点名称", "IOA", "后台对象", "后台动作", "后台时间"});
    for (const auto &r : m_data.backendResults) {
        const int row = table->rowCount();
        table->insertRow(row);
        auto *stItem = new QTableWidgetItem(r.status);
        if (r.status == "PASS") stItem->setForeground(Qt::darkGreen);
        else if (r.status == "SUSPECT") stItem->setForeground(QColor(255, 140, 0));
        else stItem->setForeground(Qt::red);
        table->setItem(row, 0, stItem);
        table->setItem(row, 1, new QTableWidgetItem(r.name));
        table->setItem(row, 2, new QTableWidgetItem(
            r.ioa > 0 ? QString::number(r.ioa) : ""));
        table->setItem(row, 3, new QTableWidgetItem(r.backendObject));
        table->setItem(row, 4, new QTableWidgetItem(r.backendAction));
        table->setItem(row, 5, new QTableWidgetItem(
            r.backendTime.toString("yyyy-MM-dd HH:mm:ss.zzz")));
    }
    resizeTableColumnsToContents(table);
}

void ReportPageController::rebuildDetailTable()
{
    QTableWidget *table = m_view.tbw_rpt_detail;
    table->setRowCount(0);
    int pass = 0, fail = 0;
    for (const auto &r : m_data.rows) {
        if (!filterRow(r)) continue;
        appendRow(table, r, true);
        if (r.status == "PASS") pass++; else fail++;
    }
    resizeTableColumnsToContents(table);
    if (m_data.mode == QLatin1String(ProjectMode::kStationRemoteCheck)) {
        m_view.lbl_rpt_summary->setText(
            QString("可测试 %1，已执行 %2，未执行 %3；当前明细 %4 条：一致 %5，不一致 %6；"
                    "后台验证：一致 %7，可疑 %8，未找到 %9")
                .arg(m_data.total).arg(m_data.executed).arg(m_data.unexecuted)
                .arg(table->rowCount()).arg(pass).arg(fail)
                .arg(m_data.backendPass).arg(m_data.backendSuspect)
                .arg(m_data.backendNotFound));
    } else if (m_data.mode == QLatin1String(ProjectMode::kSequenceForwarding)) {
        m_view.lbl_rpt_summary->setText(m_sequenceRun.isValid()
            ? QStringLiteral("本次运行（%1）：任务 %2，已处理 %3，成功 %4，异常 %5，未执行 %6。"
                             "“完成”仅表示本地 IEC 61850 模型更新，不代表外部验收。")
                  .arg(sequenceForwardingTransferModeName(m_sequenceRun.transferMode))
                  .arg(m_data.total).arg(m_data.executed).arg(m_data.pass).arg(m_data.fail)
                  .arg(m_data.unexecuted)
            : QStringLiteral("暂无顺序转发运行记录。"));
    } else if (m_data.mode == QLatin1String(ProjectMode::kMasterStationPointMatch)) {
        m_view.lbl_rpt_summary->setText(table->rowCount() == 0
            ? QStringLiteral("最近一次运行暂无正式点级处理记录")
            : QString("执行明细 %1 条：P6更新成功 %2，处理失败 %3，暂停 %4。"
                      "更新成功不代表远动已收到，客户端仍需启用RptEna。")
                  .arg(table->rowCount()).arg(m_data.pass).arg(m_data.fail)
                  .arg(m_data.paused));
    } else {
        m_view.lbl_rpt_summary->setText(
            QString("预验收明细 %1 条：通过 %2，异常/未通过 %3")
                .arg(table->rowCount()).arg(pass).arg(fail));
    }
}

bool ReportPageController::filterRow(const ReportRow &r) const
{
    const QString kw = m_view.le_rpt_filter->text().trimmed();
    if (!kw.isEmpty() && !r.name.contains(kw, Qt::CaseInsensitive) &&
        !r.ref.contains(kw, Qt::CaseInsensitive) &&
        !r.ied.contains(kw, Qt::CaseInsensitive) &&
        !r.converted.contains(kw, Qt::CaseInsensitive) &&
        !r.reason.contains(kw, Qt::CaseInsensitive) &&
        QString::number(r.ioa) != kw)
        return false;
    if (m_data.mode == QLatin1String(ProjectMode::kSequenceForwarding)) {
        const QStringList statuses{QString(), QStringLiteral("COMPLETED"),
                       QStringLiteral("FAILED"), QStringLiteral("PENDING"),
                       QStringLiteral("UNKNOWN"), QStringLiteral("PARTIAL"), QStringLiteral("IN_PROGRESS")};
        const int index = m_view.cmb_rpt_status->currentIndex();
        if (index > 0 && index < statuses.size() && r.status != statuses.at(index))
            return false;
    } else if (m_data.mode == QLatin1String(ProjectMode::kMasterStationPointMatch)) {
        const QStringList statuses{QString(), QStringLiteral("UPDATED"),
            QStringLiteral("SEND_FAILED"), QStringLiteral("UNMAPPED"),
            QStringLiteral("AMBIGUOUS"), QStringLiteral("INVALID_VALUE"),
            QStringLiteral("PAUSED")};
        const int index = m_view.cmb_rpt_status->currentIndex();
        if (index > 0 && index < statuses.size() && r.status != statuses.at(index))
            return false;
    } else switch (m_view.cmb_rpt_status->currentIndex()) {
    case 1: if (r.status != "PASS") return false; break;
    case 2: if (r.status != "FAIL") return false; break;
    case 3: if (r.status != "TIMEOUT") return false; break;
    case 4: if (r.backendStatus != "PASS") return false; break;
    case 5: if (r.backendStatus != "SUSPECT") return false; break;
    case 6:
        if (r.backendStatus != "NOT_FOUND" && r.backendStatus != "UNMAPPED") return false;
        break;
    default: break;
    }
    const int typeIdx = m_view.cmb_rpt_type->currentIndex();
    if (typeIdx > 0 && r.type != m_view.cmb_rpt_type->itemText(typeIdx))
        return false;
    return true;
}

void ReportPageController::appendRow(QTableWidget *table, const ReportRow &r, bool colored)
{
    const int row = table->rowCount();
    table->insertRow(row);
    QString displayStatus = r.status;
    if (m_data.mode == QLatin1String(ProjectMode::kSequenceForwarding)) {
        displayStatus = SequenceForwardingPolicy::resultStatusText(r.status);
    } else if (m_data.mode == QLatin1String(ProjectMode::kMasterStationPointMatch)) {
        static const QMap<QString, QString> statusTexts{
            {QStringLiteral("UPDATED"), QStringLiteral("P6更新成功")},
            {QStringLiteral("SEND_FAILED"), QStringLiteral("发送失败")},
            {QStringLiteral("UNMAPPED"), QStringLiteral("未映射")},
            {QStringLiteral("AMBIGUOUS"), QStringLiteral("映射歧义")},
            {QStringLiteral("INVALID_VALUE"), QStringLiteral("数据无效")},
            {QStringLiteral("PAUSED"), QStringLiteral("暂停期间收到")}};
        displayStatus = statusTexts.value(r.status, r.status);
    }
    auto *stItem = new QTableWidgetItem(displayStatus);
    if (colored) {
        if (r.status == "PASS" || r.status == "UPDATED" || r.status == "COMPLETED") stItem->setForeground(Qt::darkGreen);
        else if (r.status == "PENDING") stItem->setForeground(QColor(255, 140, 0));
        else if (r.status == "PAUSED") stItem->setForeground(QColor(255, 140, 0));
        else stItem->setForeground(Qt::red);
    }
    table->setItem(row, 0, stItem);
    table->setItem(row, 1, new QTableWidgetItem(r.name));
    table->setItem(row, 2, new QTableWidgetItem(
        r.ioa > 0 ? QString::number(r.ioa) : ""));
    if (m_data.mode == QLatin1String(ProjectMode::kSequenceForwarding)) {
        table->setItem(row, 1, new QTableWidgetItem(
            r.ioa > 0 ? QString::number(r.ioa) : QString()));
        table->setItem(row, 2, new QTableWidgetItem(r.name));
        table->setItem(row, 3, new QTableWidgetItem(r.ref));
        table->setItem(row, 4, new QTableWidgetItem(r.type));
        table->setItem(row, 5, new QTableWidgetItem(r.sent));
        table->setItem(row, 6, new QTableWidgetItem(r.ied));
        table->setItem(row, 7, new QTableWidgetItem(r.converted));
        table->setItem(row, 8, new QTableWidgetItem(r.reason));
        table->setItem(row, 9, new QTableWidgetItem(r.testTime));
        return;
    }
    if (m_data.mode == QLatin1String(ProjectMode::kMasterStationPointMatch)) {
        table->setItem(row, 3, new QTableWidgetItem(r.type));
        table->setItem(row, 4, new QTableWidgetItem(r.recv));
        table->setItem(row, 5, new QTableWidgetItem(r.converted));
        table->setItem(row, 6, new QTableWidgetItem(r.quality));
        table->setItem(row, 7, new QTableWidgetItem(r.ied));
        table->setItem(row, 8, new QTableWidgetItem(r.ref));
        table->setItem(row, 9, new QTableWidgetItem(r.reason));
        table->setItem(row, 10, new QTableWidgetItem(r.testTime));
        return;
    }
    table->setItem(row, 3, new QTableWidgetItem(r.ref));
    table->setItem(row, 4, new QTableWidgetItem(r.type));
    table->setItem(row, 5, new QTableWidgetItem(r.sent));
    table->setItem(row, 6, new QTableWidgetItem(r.recv));
    table->setItem(row, 7, new QTableWidgetItem(
        r.error > 0 ? QString::number(r.error, 'f', 2) : ""));
    table->setItem(row, 8, new QTableWidgetItem(r.reason));
    table->setItem(row, 9, new QTableWidgetItem(r.testTime));
    auto *bsItem = new QTableWidgetItem(r.backendStatus);
    if (colored) {
        if (r.backendStatus == "PASS") bsItem->setForeground(Qt::darkGreen);
        else if (r.backendStatus == "SUSPECT") bsItem->setForeground(QColor(255, 140, 0));
        else if (!r.backendStatus.isEmpty()) bsItem->setForeground(Qt::red);
    }
    table->setItem(row, 10, bsItem);
    table->setItem(row, 11, new QTableWidgetItem(r.backendObject));
    table->setItem(row, 12, new QTableWidgetItem(r.backendAction));
    table->setItem(row, 13, new QTableWidgetItem(r.backendTime));
}

void ReportPageController::onExportExcel()
{
    if (m_data.mode == QLatin1String(ProjectMode::kSequenceForwarding)) {
        if (!m_sequenceRun.isValid()) {
            QMessageBox::information(m_window, QStringLiteral("导出顺序转发报告"),
                                     QStringLiteral("暂无可导出的顺序转发运行记录。"));
            return;
        }
        const QString lastDir = QSettings().value(QStringLiteral("LastOpenDir"), QDir::homePath()).toString();
        const QString savePath = QFileDialog::getSaveFileName(
            m_window, QStringLiteral("导出顺序转发报告"),
            lastDir + QStringLiteral("/顺序转发执行记录.xlsx"), QStringLiteral("Excel文件(*.xlsx)"));
        if (savePath.isEmpty())
            return;
        if (!ExcelReportWriter::exportSequenceForwardingReport(
                savePath, m_data.projectName, m_sequenceRun, m_sequenceResults,
                m_sequenceAttempts)) {
            QMessageBox::warning(m_window, QStringLiteral("导出顺序转发报告"),
                                 QStringLiteral("Excel 导出失败，请检查文件是否被占用或目录是否可写。"));
            return;
        }
        QSettings().setValue(QStringLiteral("LastOpenDir"), QFileInfo(savePath).absolutePath());
        QMessageBox::information(m_window, QStringLiteral("导出顺序转发报告"),
                                 QStringLiteral("报告已导出到：\n%1").arg(savePath));
        return;
    }
    if (m_data.rows.isEmpty()) {
        QMessageBox::information(m_window, "导出验收报告",
            "暂无报告数据，请先打开工程并完成对点测试。");
        return;
    }
    const QString lastDir = QSettings().value("LastOpenDir", QDir::homePath()).toString();
    const QString savePath = QFileDialog::getSaveFileName(
        m_window, "导出验收报告", lastDir + "/验收报告.xlsx", "Excel文件(*.xlsx)");
    if (savePath.isEmpty()) return;

    // 汇总数据（键与 exportAcceptanceReport 约定一致）
    QVariantMap stats;
    stats["projectName"] = m_data.projectName;
    stats["title"] = m_data.title;
    stats["mode"] = m_data.mode;
    stats["showBackend"] = m_data.mode == QLatin1String(ProjectMode::kStationRemoteCheck);
    stats["station"] = m_data.station;
    stats["voltage"] = m_data.voltage;
    stats["manufacturer"] = m_data.manufacturer;
    stats["createTime"] = m_data.createTime;
    stats["generatedTime"] = m_data.generatedTime;
    stats["elapsed"] = m_data.elapsed;
    stats["runStartTime"] = m_data.runStartTime;
    stats["runFinishTime"] = m_data.runFinishTime;
    stats["runState"] = m_data.runState;
    stats["total"] = m_data.total;
    stats["executed"] = m_data.executed;
    stats["unexecuted"] = m_data.unexecuted;
    stats["pass"] = m_data.pass;
    stats["fail"] = m_data.fail;
    stats["paused"] = m_data.paused;
    stats["rate"] = QString("%1%").arg(m_data.rate, 0, 'f', 1);
    stats["backendPass"] = m_data.backendPass;
    stats["backendSuspect"] = m_data.backendSuspect;
    stats["backendNotFound"] = m_data.backendNotFound;
    QVariantList typeRows;
    for (const auto &s : m_data.typeStats) {
        QVariantMap tm;
        tm["type"] = s.type;
        tm["total"] = s.total;
        tm["executed"] = s.executed;
        tm["pass"] = s.pass;
        tm["fail"] = s.fail;
        tm["unexecuted"] = s.unexecuted;
        tm["rate"] = QString("%1%").arg(s.rate, 0, 'f', 1);
        typeRows.append(tm);
    }
    stats["typeRows"] = typeRows;
    // 明细 Sheet 使用未过滤的全量数据
    QTableWidget fullTable;
    fullTable.setColumnCount(m_view.tbw_rpt_detail->columnCount());
    for (int c = 0; c < m_view.tbw_rpt_detail->columnCount(); ++c)
        fullTable.setHorizontalHeaderItem(
            c, new QTableWidgetItem(m_view.tbw_rpt_detail->horizontalHeaderItem(c)->text()));
    if (m_data.mode != QLatin1String(ProjectMode::kStationRemoteCheck)) {
        const int firstHidden = m_data.mode == QLatin1String(ProjectMode::kMasterStationPointMatch) ? 11 : 10;
        for (int column = firstHidden; column <= 13; ++column)
            fullTable.setColumnHidden(column, true);
    }
    for (const auto &r : m_data.rows)
        appendRow(&fullTable, r, false);
    if (!ExcelReportWriter::exportAcceptanceReport(savePath, &fullTable, stats)) {
        QMessageBox::warning(m_window, "导出验收报告",
                             "Excel 导出失败，请检查文件是否被占用或目录是否可写。");
        return;
    }
    QSettings().setValue("LastOpenDir", QFileInfo(savePath).absolutePath());
    QMessageBox::information(m_window, "导出验收报告", "验收报告已导出到：\n" + savePath);
}

void ReportPageController::onExportPdf()
{
    if (m_data.rows.isEmpty()) {
        QMessageBox::information(m_window, "导出验收报告",
            "暂无报告数据，请先打开工程并完成对点测试。");
        return;
    }
    const QString lastDir = QSettings().value("LastOpenDir", QDir::homePath()).toString();
    const QString savePath = QFileDialog::getSaveFileName(
        m_window, "导出验收报告", lastDir + "/验收报告.pdf", "PDF文件(*.pdf)");
    if (savePath.isEmpty()) return;
    QString err;
    const bool exported = m_data.mode == QLatin1String(ProjectMode::kSequenceForwarding)
        ? ReportPdfWriter::writeSequenceForwarding(m_data.projectName, m_sequenceRun,
                                                    m_sequenceResults, m_sequenceAttempts,
                                                    savePath, &err)
        : ReportPdfWriter::write(m_data, savePath, &err);
    if (!exported) {
        QMessageBox::warning(m_window, "导出验收报告", "PDF 导出失败：\n" + err);
        return;
    }
    QSettings().setValue("LastOpenDir", QFileInfo(savePath).absolutePath());
    QMessageBox::information(m_window, "导出验收报告", "PDF 已导出到：\n" + savePath);
}
