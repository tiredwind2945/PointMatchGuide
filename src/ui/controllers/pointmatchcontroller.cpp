#include "pointmatchcontroller.h"

#include "mainwindow.h"
#include "ui_mainwindow.h"
#include "pointmatchengine.h"
#include "pointmatchconfigdialog.h"
#include "dbmanager.h"
#include "parser/xlsxparser.h"
#include "ui/simuuihelper.h"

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

PointMatchController::PointMatchController(Ui::MainWindow *ui, MainWindow *window,
                                           PointMatchEngine *engine)
    : QObject(window)
    , ui(ui)
    , m_window(window)
    , m_engine(engine)
{
}

void PointMatchController::init()
{
    ui->cmb_ptm_scope->addItems({"全部", "仅AUTO", "仅MANUAL", "仅UNMAPPED", "仅未测", "仅失败"});
    ui->cmb_ptm_type->addItems({"全部", "遥信", "遥测", "遥控", "遥调"});

    ui->tbw_ptm_result->setColumnCount(9);
    ui->tbw_ptm_result->setHorizontalHeaderLabels(
        {"序号", "状态", "点名称", "IOA", "Reference", "发送值", "接收值", "误差(%)", "原因"});
    ui->tbw_ptm_result->setSelectionBehavior(QAbstractItemView::SelectRows);
    ui->tbw_ptm_result->setEditTriggers(QAbstractItemView::NoEditTriggers);
    ui->tbw_ptm_result->setAlternatingRowColors(true);
    ui->tbw_ptm_result->horizontalHeader()->setStretchLastSection(true);
    ui->tbw_ptm_result->verticalHeader()->setVisible(false);

    ui->prg_ptm_progress->setRange(0, 100);
    ui->prg_ptm_progress->setValue(0);

    connect(ui->btn_ptm_start, &QPushButton::clicked, this, &PointMatchController::onStart);
    connect(ui->btn_ptm_stop, &QPushButton::clicked, this, &PointMatchController::onStop);
    connect(ui->btn_ptm_pause, &QPushButton::clicked, this, &PointMatchController::onPause);
    connect(ui->btn_ptm_config, &QPushButton::clicked, this, &PointMatchController::onConfig);
    connect(ui->btn_ptm_export, &QPushButton::clicked, this, &PointMatchController::onExport);
    connect(ui->chk_ptm_advanced, &QCheckBox::toggled,
            m_window, &MainWindow::setStationAdvancedDebugVisible);
    connect(ui->tbw_ptm_result, &QTableWidget::cellDoubleClicked,
            this, &PointMatchController::onTableDoubleClicked);
    connect(m_engine, &PointMatchEngine::pointStarted,
            this, &PointMatchController::onPointStarted);
    connect(m_engine, &PointMatchEngine::pointFinished,
            this, &PointMatchController::onPointFinished);
    connect(m_engine, &PointMatchEngine::finished,
            this, &PointMatchController::onFinished);

    auto *statusTimer = new QTimer(this);
    statusTimer->setInterval(2000);
    connect(statusTimer, &QTimer::timeout, this, &PointMatchController::refreshLinkStatus);
    statusTimer->start();
    refreshLinkStatus();
}

void PointMatchController::reset()
{
    if (m_engine && m_engine->isRunning())
        m_engine->stop();
    ui->tbw_ptm_result->setRowCount(0);
    m_finishedCount = 0;
    ui->prg_ptm_progress->setValue(0);
    ui->lbl_ptm_current->setText("就绪");
    ui->lbl_ptm_summary->clear();
    ui->btn_ptm_start->setEnabled(true);
    ui->btn_ptm_stop->setEnabled(false);
    ui->btn_ptm_pause->setText("暂停");
    ui->btn_ptm_pause->setEnabled(false);
    refreshLinkStatus();
}

// ================= 控制 =================

void PointMatchController::onStart()
{
    if (!m_engine || m_engine->isRunning()) return;
    if (!DBManager::instance().isProjectOpen()) {
        QMessageBox::information(m_window, "自动对点", "请先打开工程！");
        return;
    }
    if (!m_engine->isLinkReady()) {
        QMessageBox::warning(m_window, "自动对点",
            "对点链路未就绪：\n"
            "1. 请先在「主站模拟」tab 连接 104；\n"
            "2. 请启动「装置模拟」61850 服务，并确保远动装置已接入。");
        return;
    }
    if (m_engine->serverClientCount() == 0) {
        if (QMessageBox::question(m_window, "自动对点",
                "当前 61850 服务没有在线 Client（远动可能未接入），对点将全部超时。\n仍要继续吗？",
                QMessageBox::Yes | QMessageBox::No) != QMessageBox::Yes)
            return;
    }

    ui->tbw_ptm_result->setRowCount(0);
    m_finishedCount = 0;
    ui->prg_ptm_progress->setValue(0);
    ui->lbl_ptm_summary->clear();
    m_startTime = QDateTime::currentDateTime();

    const QStringList scopeKeys = {"", "AUTO", "MANUAL", "UNMAPPED", "UNTESTED", "FAILED"};
    const QString scope = scopeKeys.value(ui->cmb_ptm_scope->currentIndex());
    ui->btn_ptm_start->setEnabled(false);
    ui->btn_ptm_stop->setEnabled(true);
    ui->btn_ptm_pause->setText("暂停");
    ui->btn_ptm_pause->setEnabled(true);
    m_engine->start(DBManager::instance().currentProjectId(),
                    scope, ui->cmb_ptm_type->currentIndex(),
                    ui->spn_ptm_testvalue->value());
}

void PointMatchController::onStop()
{
    if (m_engine) m_engine->stop();
}

void PointMatchController::onPause()
{
    if (!m_engine || !m_engine->isRunning()) return;
    if (m_engine->isPaused()) {
        m_engine->resume();
        ui->btn_ptm_pause->setText("暂停");
    } else {
        m_engine->pause();
        ui->btn_ptm_pause->setText("继续");
    }
}

void PointMatchController::onConfig()
{
    if (!DBManager::instance().isProjectOpen()) {
        QMessageBox::information(m_window, "对点参数", "请先打开工程！");
        return;
    }
    PointMatchConfigDialog dlg(m_window);
    dlg.exec();
}

void PointMatchController::onExport()
{
    if (ui->tbw_ptm_result->rowCount() == 0) {
        QMessageBox::information(m_window, "导出结果", "暂无对点结果，请先执行对点。");
        return;
    }
    const QString lastDir = QSettings().value("LastOpenDir", QDir::homePath()).toString();
    const QString savePath = QFileDialog::getSaveFileName(
        m_window, "导出对点结果", lastDir + "/对点结果.xlsx", "Excel文件(*.xlsx)");
    if (savePath.isEmpty()) return;
    XlsxParser::exportDataTable(savePath, ui->tbw_ptm_result);
    QSettings().setValue("LastOpenDir", QFileInfo(savePath).absolutePath());
    QMessageBox::information(m_window, "导出结果", "对点结果已导出。");
}

// ================= 进度与结果 =================

void PointMatchController::onTableDoubleClicked(int row, int)
{
    if (!ui->tbw_ptm_result->item(row, 0)) return;
    if (m_engine && m_engine->isRunning()) {
        QMessageBox::information(m_window, "单点重测", "请先停止当前对点，再双击重测单点。");
        return;
    }
    const int mappingId = ui->tbw_ptm_result->item(row, 0)->data(Qt::UserRole).toInt();
    if (mappingId <= 0) return;
    if (DBManager::instance().isProjectOpen())
        m_engine->retest(DBManager::instance().currentProjectId(),
                         mappingId, ui->spn_ptm_testvalue->value());
}

void PointMatchController::onPointStarted(int index, int total, const QString &name)
{
    ui->prg_ptm_progress->setRange(0, total);
    ui->prg_ptm_progress->setValue(index - 1);

    QString text = QString("[%1/%2] %3").arg(index).arg(total).arg(name);
    if (index > 0 && m_startTime.isValid()) {
        const qint64 elapsedMs = m_startTime.msecsTo(QDateTime::currentDateTime());
        const qint64 remainSec = elapsedMs * (total - index + 1) / qMax(1, index) / 1000;
        text += QString("  剩余约 %1s").arg(remainSec);
    }
    ui->lbl_ptm_current->setText(text);
}

void PointMatchController::onPointFinished(const PtmResult &r)
{
    appendRow(r);
    m_finishedCount++;
    ui->prg_ptm_progress->setValue(m_finishedCount);
}

void PointMatchController::onFinished(int total, int pass, int fail)
{
    ui->btn_ptm_start->setEnabled(true);
    ui->btn_ptm_stop->setEnabled(false);
    ui->btn_ptm_pause->setText("暂停");
    ui->btn_ptm_pause->setEnabled(false);
    ui->lbl_ptm_current->setText("完成");

    const double rate = total > 0 ? 100.0 * pass / total : 0.0;
    QString elapsed = "—";
    if (m_startTime.isValid()) {
        elapsed = QString::number(m_startTime.secsTo(QDateTime::currentDateTime())) + "s";
    }
    ui->lbl_ptm_summary->setText(QString("共 %1 点，通过 %2，失败 %3，通过率 %4%，耗时 %5")
        .arg(total).arg(pass).arg(fail).arg(rate, 0, 'f', 1).arg(elapsed));
}

void PointMatchController::refreshLinkStatus()
{
    if (!m_engine) return;
    const bool c104 = m_engine->link104Connected();
    const bool srv = m_engine->serverRunning();

    ui->lbl_ptm_link104->setText(QString("104：%1").arg(c104 ? "已连接" : "未连接"));
    ui->lbl_ptm_link104->setStyleSheet(c104 ? "color: green; font-weight: bold;" : "color: red;");
    ui->lbl_ptm_link61850->setText(QString("61850服务：%1").arg(srv ? "运行中" : "已停止"));
    ui->lbl_ptm_link61850->setStyleSheet(srv ? "color: green; font-weight: bold;" : "color: red;");
    ui->lbl_ptm_linkclient->setText(QString("Client：%1").arg(m_engine->serverClientCount()));
    ui->lbl_ptm_linkreport->setText(QString("Report：%1").arg(m_engine->serverReportCount()));
}

void PointMatchController::appendRow(const PtmResult &r)
{
    QTableWidget *table = ui->tbw_ptm_result;
    const int row = table->rowCount();
    table->insertRow(row);

    auto *stItem = new QTableWidgetItem(r.status);
    if (r.status == "PASS") stItem->setForeground(Qt::darkGreen);
    else if (r.status == "TIMEOUT") stItem->setForeground(Qt::darkYellow);
    else stItem->setForeground(Qt::red);

    auto *noItem = new QTableWidgetItem(QString::number(row + 1));
    noItem->setData(Qt::UserRole, r.mappingId);
    table->setItem(row, 0, noItem);
    table->setItem(row, 1, stItem);
    table->setItem(row, 2, new QTableWidgetItem(r.name));
    table->setItem(row, 3, new QTableWidgetItem(r.ioa > 0 ? QString::number(r.ioa) : ""));
    table->setItem(row, 4, new QTableWidgetItem(r.ref));
    table->setItem(row, 5, new QTableWidgetItem(r.sent));
    table->setItem(row, 6, new QTableWidgetItem(r.recv));
    table->setItem(row, 7, new QTableWidgetItem(r.error > 0 ? QString::number(r.error, 'f', 2) : ""));
    table->setItem(row, 8, new QTableWidgetItem(r.reason));

    resizeTableColumnsToContents(table);
    table->horizontalHeader()->setStretchLastSection(true);
    table->scrollToBottom();
}
