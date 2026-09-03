#include "backendverifycontroller.h"

#include "store/facade/dbmanager.h"
#include "pointmatch/stationremotecheck/core/stationremotecheckengine.h"
#include "report/excelreportwriter.h"
#include "ui/helpers/simuuihelper.h"

#include <QPushButton>
#include <QLabel>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QHeaderView>
#include <QFileDialog>
#include <QFileInfo>
#include <QDoubleSpinBox>
#include <QSpinBox>
#include <QSettings>
#include <QDir>
#include <QMessageBox>

namespace {
QVector<BackendHistoryEventRecord> toRecords(const QVector<HistoryEvent> &events)
{
    QVector<BackendHistoryEventRecord> records;
    records.reserve(events.size());
    for (const auto &event : events) {
        BackendHistoryEventRecord record;
        record.seq = event.seq; record.level = event.level; record.time = event.time;
        record.station = event.station; record.bay = event.bay; record.device = event.device;
        record.object = event.object; record.action = event.action;
        records.append(record);
    }
    return records;
}

QVector<HistoryEvent> fromRecords(const QVector<BackendHistoryEventRecord> &records)
{
    QVector<HistoryEvent> events;
    events.reserve(records.size());
    for (const auto &record : records) {
        HistoryEvent event;
        event.seq = record.seq; event.level = record.level; event.time = record.time;
        event.station = record.station; event.bay = record.bay; event.device = record.device;
        event.object = record.object; event.action = record.action;
        events.append(event);
    }
    return events;
}
}

BackendVerifyController::BackendVerifyController(const BackendVerifyView &view, QWidget *window,
                                                 StationRemoteCheckEngine *engine)
    : QObject(window)
    , m_view(view)
    , m_window(window)
    , m_engine(engine)
{
}

void BackendVerifyController::init()
{
    m_view.tbw_bv_master_events->setColumnCount(5);
    m_view.tbw_bv_master_events->setHorizontalHeaderLabels(
        {"104 IOA", "模拟主站值", "品质", "源端时标", "模拟主站接收时间"});
    m_view.tbw_bv_master_events->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_view.tbw_bv_master_events->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_view.tbw_bv_master_events->setAlternatingRowColors(true);
    m_view.tbw_bv_master_events->horizontalHeader()->setStretchLastSection(true);
    m_view.tbw_bv_master_events->verticalHeader()->setVisible(false);

    m_view.tbw_bv_events->setColumnCount(8);
    m_view.tbw_bv_events->setHorizontalHeaderLabels(
        {"时间", "等级", "厂站", "间隔", "装置", "告警对象", "告警动作", "序号"});
    m_view.tbw_bv_events->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_view.tbw_bv_events->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_view.tbw_bv_events->setAlternatingRowColors(true);
    m_view.tbw_bv_events->horizontalHeader()->setStretchLastSection(true);
    m_view.tbw_bv_events->verticalHeader()->setVisible(false);

    m_view.tbw_bv_results->setColumnCount(13);
    m_view.tbw_bv_results->setHorizontalHeaderLabels(
        {"结果", "主站点表名称", "104 IOA", "模拟主站值", "源端时标",
         "模拟主站接收时间", "后台时间", "厂站", "间隔", "装置",
         "后台对象", "后台动作", "备注"});
    m_view.tbw_bv_results->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_view.tbw_bv_results->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_view.tbw_bv_results->setAlternatingRowColors(true);
    m_view.tbw_bv_results->horizontalHeader()->setStretchLastSection(true);
    m_view.tbw_bv_results->verticalHeader()->setVisible(false);

    connect(m_view.btn_bv_import, &QPushButton::clicked, this, &BackendVerifyController::onImport);
    connect(m_view.btn_bv_verify, &QPushButton::clicked, this, &BackendVerifyController::onVerify);
    connect(m_view.btn_bv_export, &QPushButton::clicked, this, &BackendVerifyController::onExport);
    if (m_engine) {
        connect(m_engine, &StationRemoteCheckEngine::acceptedMasterYx,
                this, &BackendVerifyController::onMasterYxReceived);
        connect(m_engine, &StationRemoteCheckEngine::pointStarted, this,
                [this](int, int, const QString &) {
            if (!m_captureRun) {
                m_masterEvents.clear();
                // 新一轮测试必须等待本轮监控后台导出的日志，禁止沿用上一轮文件误判。
                m_events.clear();
                m_results.clear();
                m_filePath.clear();
                m_view.tbw_bv_master_events->setRowCount(0);
                m_view.tbw_bv_events->setRowCount(0);
                m_view.tbw_bv_results->setRowCount(0);
                m_view.lbl_bv_filestatus->setText(QStringLiteral("等待导入本轮告警文件"));
                m_captureRun = true;
                // 仅在正式收到首条遥信时创建后台验证轮次；纯遥测/遥控任务
                // 不应生成空轮次并遮蔽上一轮有效后台验证记录。
                m_runId = -1;
            }
        });
        connect(m_engine, &StationRemoteCheckEngine::finished, this,
                [this](int, int, int, PtmFinishReason) {
            m_captureRun = false;
            if (m_runId > 0)
                DBManager::instance().finishBackendVerificationRun(m_runId);
            m_view.lbl_bv_summary->setText(
                QStringLiteral("模拟主站已收到 %1 条任务遥信；请导入后台日志后开始比对")
                    .arg(m_masterEvents.size()));
        });
    }
}

void BackendVerifyController::reset()
{
    m_events.clear();
    m_masterEvents.clear();
    m_results.clear();
    m_captureRun = false;
    m_runId = -1;
    m_filePath.clear();
    m_view.lbl_bv_filestatus->setText("未导入告警文件");
    m_view.tbw_bv_events->setRowCount(0);
    m_view.tbw_bv_master_events->setRowCount(0);
    m_view.tbw_bv_results->setRowCount(0);
    m_view.lbl_bv_summary->clear();
}

void BackendVerifyController::reloadPersisted()
{
    reset();
    if (!DBManager::instance().isProjectOpen()) return;
    m_runId = DBManager::instance().latestBackendVerificationRunId(
        DBManager::instance().currentProjectId());
    if (m_runId <= 0) return;
    m_filePath = DBManager::instance().backendVerificationSourceFile(m_runId);
    m_masterEvents = DBManager::instance().loadBackendMasterEvents(m_runId);
    m_events = fromRecords(DBManager::instance().loadBackendHistoryEvents(m_runId));
    m_results = DBManager::instance().loadBackendVerificationResults(m_runId);
    refreshMasterEventTable();
    refreshEventTable();
    refreshResultTable(m_results);
    m_view.lbl_bv_filestatus->setText(QStringLiteral("已恢复：%1（%2 条）")
        .arg(m_filePath.isEmpty() ? QStringLiteral("后台日志")
                                  : QFileInfo(m_filePath).fileName())
        .arg(m_events.size()));
    m_view.lbl_bv_summary->setText(
        QStringLiteral("已恢复：模拟主站遥信 %1 条，比对结果 %2 条")
            .arg(m_masterEvents.size()).arg(m_results.size()));
}

void BackendVerifyController::onImport()
{
    if (!DBManager::instance().isProjectOpen()) {
        QMessageBox::information(m_window, "导入告警记录", "请先打开工程！");
        return;
    }
    const QString lastDir = QSettings().value("LastOpenDir", QDir::homePath()).toString();
    const QString path = QFileDialog::getOpenFileName(
        m_window, "导入告警记录文件", lastDir, "告警记录(*.csv *.txt *.xlsx);;所有文件(*.*)");
    if (path.isEmpty()) return;

    HistoryEventParser parser;
    const auto status = parser.parseFile(path);
    if (!status) {
        QMessageBox::warning(m_window, "导入告警记录",
            QString("解析失败：%1").arg(status.error().message));
        return;
    }

    m_events = parser.events();
    m_filePath = path;
    m_view.lbl_bv_filestatus->setText(QString("文件：%1（编码 %2，共 %3 条）")
        .arg(QFileInfo(path).fileName()).arg(parser.encoding()).arg(m_events.size()));
    refreshEventTable();
    if (m_runId > 0 && !DBManager::instance().replaceBackendHistoryEvents(
            m_runId, toRecords(m_events), m_filePath)) {
        QMessageBox::warning(m_window, "导入告警记录", "告警日志已解析，但持久化失败。");
    }
    QSettings().setValue("LastOpenDir", QFileInfo(path).absolutePath());
    QMessageBox::information(m_window, "导入告警记录",
        QString("已导入 %1 条告警记录。").arg(m_events.size()));
}

void BackendVerifyController::onVerify()
{
    if (m_events.isEmpty()) {
        QMessageBox::information(m_window, "后台比对", "请先导入告警记录文件！");
        return;
    }
    if (!DBManager::instance().isProjectOpen()) {
        QMessageBox::information(m_window, "后台比对", "请先打开工程！");
        return;
    }

    const auto mappings = DBManager::instance().loadPointMappings(
        DBManager::instance().currentProjectId());
    if (m_masterEvents.isEmpty()) {
        QMessageBox::information(m_window, "后台比对",
            "当前没有模拟主站在自动对点期间实际收到的遥信，请先执行站内遥信测试。");
        return;
    }
    m_results = BackendVerifier::verify(
        m_masterEvents, m_events, mappings,
        m_view.spb_bv_threshold->value(), m_view.spb_bv_window->value());

    refreshResultTable(m_results);
    if (m_runId > 0
        && !DBManager::instance().replaceBackendVerificationResults(m_runId, m_results)) {
        QMessageBox::warning(m_window, "后台比对", "比对完成，但结果持久化失败。");
    }

    int pass = 0, suspect = 0, notFound = 0;
    for (const auto &r : m_results) {
        if (r.status == "PASS") pass++;
        else if (r.status == "SUSPECT") suspect++;
        else notFound++;
    }
    m_view.lbl_bv_summary->setText(QString("模拟主站收到 %1 条遥信：一致 %2，可疑 %3，未找到/未映射 %4，一致率 %5%")
        .arg(m_results.size()).arg(pass).arg(suspect).arg(notFound)
        .arg(m_results.isEmpty() ? 0.0 : 100.0 * pass / m_results.size(), 0, 'f', 1));
}

void BackendVerifyController::onExport()
{
    if (m_view.tbw_bv_results->rowCount() == 0) {
        QMessageBox::information(m_window, "导出比对结果", "暂无比对结果，请先导入告警并比对。");
        return;
    }
    const QString lastDir = QSettings().value("LastOpenDir", QDir::homePath()).toString();
    const QString savePath = QFileDialog::getSaveFileName(
        m_window, "导出比对结果", lastDir + "/后台比对结果.xlsx", "Excel文件(*.xlsx)");
    if (savePath.isEmpty()) return;
    ExcelReportWriter::exportDataTable(savePath, m_view.tbw_bv_results);
    QSettings().setValue("LastOpenDir", QFileInfo(savePath).absolutePath());
    QMessageBox::information(m_window, "导出比对结果", "比对结果已导出。");
}

void BackendVerifyController::refreshEventTable()
{
    QTableWidget *table = m_view.tbw_bv_events;
    table->setRowCount(0);
    for (const auto &e : m_events) {
        const int row = table->rowCount();
        table->insertRow(row);
        table->setItem(row, 0,
            new QTableWidgetItem(e.time.toString("yyyy-MM-dd HH:mm:ss.zzz")));
        table->setItem(row, 1, new QTableWidgetItem(e.level));
        table->setItem(row, 2, new QTableWidgetItem(e.station));
        table->setItem(row, 3, new QTableWidgetItem(e.bay));
        table->setItem(row, 4, new QTableWidgetItem(e.device));
        table->setItem(row, 5, new QTableWidgetItem(e.object));
        table->setItem(row, 6, new QTableWidgetItem(e.action));
        table->setItem(row, 7, new QTableWidgetItem(QString::number(e.seq)));
    }
    resizeTableColumnsToContents(table);
    table->horizontalHeader()->setStretchLastSection(true);
}

void BackendVerifyController::refreshResultTable(const QVector<BackendVerifyResult> &results)
{
    QTableWidget *table = m_view.tbw_bv_results;
    table->setRowCount(0);
    for (const auto &r : results) {
        const int row = table->rowCount();
        table->insertRow(row);

        auto *stItem = new QTableWidgetItem(r.status);
        if (r.status == "PASS") stItem->setForeground(Qt::darkGreen);
        else if (r.status == "SUSPECT") stItem->setForeground(QColor(255, 140, 0));
        else stItem->setForeground(Qt::red);
        table->setItem(row, 0, stItem);
        table->setItem(row, 1, new QTableWidgetItem(r.name));
        table->setItem(row, 2, new QTableWidgetItem(r.ioa > 0 ? QString::number(r.ioa) : ""));
        table->setItem(row, 3, new QTableWidgetItem(r.sent));
        table->setItem(row, 4, new QTableWidgetItem(
            r.sourceTime.isValid()
                ? r.sourceTime.toString("yyyy-MM-dd HH:mm:ss.zzz") : ""));
        table->setItem(row, 5, new QTableWidgetItem(
            r.receivedTime.isValid()
                ? r.receivedTime.toString("yyyy-MM-dd HH:mm:ss.zzz") : ""));
        table->setItem(row, 6, new QTableWidgetItem(
            r.backendTime.isValid() ? r.backendTime.toString("yyyy-MM-dd HH:mm:ss.zzz") : ""));
        table->setItem(row, 7, new QTableWidgetItem(r.backendStation));
        table->setItem(row, 8, new QTableWidgetItem(r.backendBay));
        table->setItem(row, 9, new QTableWidgetItem(r.backendDevice));
        table->setItem(row, 10, new QTableWidgetItem(r.backendObject));
        table->setItem(row, 11, new QTableWidgetItem(r.backendAction));
        table->setItem(row, 12, new QTableWidgetItem(r.note));
    }
    resizeTableColumnsToContents(table);
    table->horizontalHeader()->setStretchLastSection(true);
}

void BackendVerifyController::refreshMasterEventTable()
{
    QTableWidget *table = m_view.tbw_bv_master_events;
    table->setRowCount(0);
    for (const auto &event : m_masterEvents) {
        const int row = table->rowCount();
        table->insertRow(row);
        table->setItem(row, 0, new QTableWidgetItem(QString::number(event.ioa)));
        table->setItem(row, 1, new QTableWidgetItem(
            event.value ? QStringLiteral("合") : QStringLiteral("分")));
        table->setItem(row, 2, new QTableWidgetItem(
            event.quality == 0 ? QStringLiteral("GOOD")
                               : QStringLiteral("0x%1").arg(event.quality, 2, 16, QLatin1Char('0'))));
        table->setItem(row, 3, new QTableWidgetItem(
            event.sourceTime.isValid()
                ? event.sourceTime.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz"))
                : QStringLiteral("无时标")));
        table->setItem(row, 4, new QTableWidgetItem(
            event.receivedTime.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz"))));
    }
    resizeTableColumnsToContents(table);
    table->horizontalHeader()->setStretchLastSection(true);
}

void BackendVerifyController::onMasterYxReceived(quint32 ioa, bool value, quint8 quality,
                                                 const QDateTime &sourceTime,
                                                 const QDateTime &receivedTime)
{
    // 只记录正式站内自动对点运行期间的遥信，排除总召和高级调试页人工报文。
    if (!m_captureRun || !m_engine || !m_engine->isRunning())
        return;
    MasterStationYxEvent event;
    event.ioa = ioa;
    event.value = value;
    event.quality = quality;
    event.sourceTime = sourceTime;
    event.receivedTime = receivedTime.isValid()
        ? receivedTime : QDateTime::currentDateTime();
    if (m_runId <= 0)
        m_runId = DBManager::instance().beginBackendVerificationRun(
            DBManager::instance().currentProjectId());
    m_masterEvents.append(event);
    if (m_runId > 0 && !DBManager::instance().appendBackendMasterEvent(m_runId, event))
        m_view.lbl_bv_summary->setText(QStringLiteral("模拟主站遥信持久化失败，请检查工程库"));
    refreshMasterEventTable();
}
