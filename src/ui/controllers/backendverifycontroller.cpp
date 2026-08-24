#include "backendverifycontroller.h"

#include "mainwindow.h"
#include "ui_mainwindow.h"
#include "dbmanager.h"
#include "report/excelreportwriter.h"
#include "ui/simuuihelper.h"

#include <QPushButton>
#include <QLabel>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QHeaderView>
#include <QFileDialog>
#include <QFileInfo>
#include <QSettings>
#include <QDir>
#include <QMessageBox>

BackendVerifyController::BackendVerifyController(Ui::MainWindow *ui, MainWindow *window)
    : QObject(window)
    , ui(ui)
    , m_window(window)
{
}

void BackendVerifyController::init()
{
    ui->tbw_bv_events->setColumnCount(8);
    ui->tbw_bv_events->setHorizontalHeaderLabels(
        {"时间", "等级", "厂站", "间隔", "装置", "告警对象", "告警动作", "序号"});
    ui->tbw_bv_events->setSelectionBehavior(QAbstractItemView::SelectRows);
    ui->tbw_bv_events->setEditTriggers(QAbstractItemView::NoEditTriggers);
    ui->tbw_bv_events->setAlternatingRowColors(true);
    ui->tbw_bv_events->horizontalHeader()->setStretchLastSection(true);
    ui->tbw_bv_events->verticalHeader()->setVisible(false);

    ui->tbw_bv_results->setColumnCount(9);
    ui->tbw_bv_results->setHorizontalHeaderLabels(
        {"结果", "点名称", "IOA", "发送值", "发送时间", "后台时间", "后台对象", "后台动作", "备注"});
    ui->tbw_bv_results->setSelectionBehavior(QAbstractItemView::SelectRows);
    ui->tbw_bv_results->setEditTriggers(QAbstractItemView::NoEditTriggers);
    ui->tbw_bv_results->setAlternatingRowColors(true);
    ui->tbw_bv_results->horizontalHeader()->setStretchLastSection(true);
    ui->tbw_bv_results->verticalHeader()->setVisible(false);

    connect(ui->btn_bv_import, &QPushButton::clicked, this, &BackendVerifyController::onImport);
    connect(ui->btn_bv_verify, &QPushButton::clicked, this, &BackendVerifyController::onVerify);
    connect(ui->btn_bv_export, &QPushButton::clicked, this, &BackendVerifyController::onExport);
}

void BackendVerifyController::reset()
{
    m_events.clear();
    m_filePath.clear();
    ui->lbl_bv_filestatus->setText("未导入告警文件");
    ui->tbw_bv_events->setRowCount(0);
    ui->tbw_bv_results->setRowCount(0);
    ui->lbl_bv_summary->clear();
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
    ui->lbl_bv_filestatus->setText(QString("文件：%1（编码 %2，共 %3 条）")
        .arg(QFileInfo(path).fileName()).arg(parser.encoding()).arg(m_events.size()));
    refreshEventTable();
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
    const auto results = BackendVerifier::verify(
        m_events, mappings, ui->spb_bv_threshold->value(), ui->spb_bv_window->value());

    refreshResultTable(results);

    int pass = 0, suspect = 0, notFound = 0;
    for (const auto &r : results) {
        if (r.status == "PASS") pass++;
        else if (r.status == "SUSPECT") suspect++;
        else notFound++;
    }
    ui->lbl_bv_summary->setText(QString("已测 %1 点：一致 %2，可疑 %3，未找到 %4，一致率 %5%")
        .arg(results.size()).arg(pass).arg(suspect).arg(notFound)
        .arg(results.isEmpty() ? 0.0 : 100.0 * pass / results.size(), 0, 'f', 1));
}

void BackendVerifyController::onExport()
{
    if (ui->tbw_bv_results->rowCount() == 0) {
        QMessageBox::information(m_window, "导出比对结果", "暂无比对结果，请先导入告警并比对。");
        return;
    }
    const QString lastDir = QSettings().value("LastOpenDir", QDir::homePath()).toString();
    const QString savePath = QFileDialog::getSaveFileName(
        m_window, "导出比对结果", lastDir + "/后台比对结果.xlsx", "Excel文件(*.xlsx)");
    if (savePath.isEmpty()) return;
    ExcelReportWriter::exportDataTable(savePath, ui->tbw_bv_results);
    QSettings().setValue("LastOpenDir", QFileInfo(savePath).absolutePath());
    QMessageBox::information(m_window, "导出比对结果", "比对结果已导出。");
}

void BackendVerifyController::refreshEventTable()
{
    QTableWidget *table = ui->tbw_bv_events;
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
    QTableWidget *table = ui->tbw_bv_results;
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
            r.sentTime.isValid() ? r.sentTime.toLocalTime().toString("yyyy-MM-dd HH:mm:ss") : ""));
        table->setItem(row, 5, new QTableWidgetItem(
            r.backendTime.isValid() ? r.backendTime.toString("yyyy-MM-dd HH:mm:ss.zzz") : ""));
        table->setItem(row, 6, new QTableWidgetItem(r.backendObject));
        table->setItem(row, 7, new QTableWidgetItem(r.backendAction));
        table->setItem(row, 8, new QTableWidgetItem(r.note));
    }
    resizeTableColumnsToContents(table);
    table->horizontalHeader()->setStretchLastSection(true);
}
