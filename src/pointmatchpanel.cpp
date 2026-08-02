#include "pointmatchpanel.h"

#include "pointmatchengine.h"
#include "pointmatchconfigdialog.h"
#include "dbmanager.h"
#include "parser/xlsxparser.h"

#include <QComboBox>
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
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QMessageBox>

PointMatchPanel::PointMatchPanel(PointMatchEngine *engine, QWidget *parent)
    : QWidget(parent)
    , m_engine(engine)
{
    m_scope = new QComboBox(this);
    m_scope->addItems({"全部", "仅AUTO", "仅MANUAL", "仅UNMAPPED", "仅未测", "仅失败"});
    m_type = new QComboBox(this);
    m_type->addItems({"全部", "遥信", "遥测", "遥控", "遥调"});

    m_testValue = new QDoubleSpinBox(this);
    m_testValue->setRange(-1000000.0, 1000000.0);
    m_testValue->setDecimals(2);
    m_testValue->setValue(50.0);

    m_btnStart = new QPushButton("开始对点", this);
    m_btnStop = new QPushButton("停止", this);
    m_btnPause = new QPushButton("暂停", this);
    m_btnConfig = new QPushButton("对点参数", this);
    m_btnExport = new QPushButton("导出结果", this);
    m_btnStop->setEnabled(false);
    m_btnPause->setEnabled(false);

    m_progress = new QProgressBar(this);
    m_progress->setRange(0, 100);
    m_progress->setValue(0);
    m_current = new QLabel("就绪", this);
    m_summary = new QLabel(this);
    m_summary->setStyleSheet("font-weight: bold;");

    // ---- 链路状态行 ----
    m_lblLink104 = new QLabel("104：—", this);
    m_lblLink61850 = new QLabel("61850服务：—", this);
    m_lblLinkClient = new QLabel("Client：0", this);
    m_lblLinkReport = new QLabel("Report：0", this);
    auto *linkRow = new QHBoxLayout;
    linkRow->addWidget(m_lblLink104);
    linkRow->addSpacing(16);
    linkRow->addWidget(m_lblLink61850);
    linkRow->addSpacing(16);
    linkRow->addWidget(m_lblLinkClient);
    linkRow->addSpacing(16);
    linkRow->addWidget(m_lblLinkReport);
    linkRow->addStretch();

    m_table = new QTableWidget(this);
    m_table->setColumnCount(9);
    m_table->setHorizontalHeaderLabels(
        {"序号", "状态", "点名称", "IOA", "Reference", "发送值", "接收值", "误差(%)", "原因"});
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setAlternatingRowColors(true);
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->verticalHeader()->setVisible(false);

    auto *cfgRow = new QHBoxLayout;
    cfgRow->addWidget(new QLabel("范围:", this));
    cfgRow->addWidget(m_scope);
    cfgRow->addWidget(new QLabel("类型:", this));
    cfgRow->addWidget(m_type);
    cfgRow->addWidget(new QLabel("测试值:", this));
    cfgRow->addWidget(m_testValue);
    cfgRow->addStretch();
    cfgRow->addWidget(m_btnStart);
    cfgRow->addWidget(m_btnPause);
    cfgRow->addWidget(m_btnStop);
    cfgRow->addWidget(m_btnConfig);
    cfgRow->addWidget(m_btnExport);

    auto *statusRow = new QHBoxLayout;
    statusRow->addWidget(m_progress, 1);
    statusRow->addWidget(m_current);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addLayout(linkRow);
    layout->addLayout(cfgRow);
    layout->addLayout(statusRow);
    layout->addWidget(m_table, 1);
    layout->addWidget(m_summary);

    connect(m_btnStart, &QPushButton::clicked, this, &PointMatchPanel::onStart);
    connect(m_btnStop, &QPushButton::clicked, this, &PointMatchPanel::onStop);
    connect(m_btnPause, &QPushButton::clicked, this, &PointMatchPanel::onPause);
    connect(m_btnConfig, &QPushButton::clicked, this, &PointMatchPanel::onConfig);
    connect(m_btnExport, &QPushButton::clicked, this, &PointMatchPanel::onExport);
    connect(m_table, &QTableWidget::cellDoubleClicked,
            this, &PointMatchPanel::onTableDoubleClicked);
    connect(m_engine, &PointMatchEngine::pointStarted,
            this, &PointMatchPanel::onPointStarted);
    connect(m_engine, &PointMatchEngine::pointFinished,
            this, &PointMatchPanel::onPointFinished);
    connect(m_engine, &PointMatchEngine::finished,
            this, &PointMatchPanel::onFinished);

    m_statusTimer = new QTimer(this);
    m_statusTimer->setInterval(2000);
    connect(m_statusTimer, &QTimer::timeout, this, &PointMatchPanel::refreshLinkStatus);
    m_statusTimer->start();
    refreshLinkStatus();
}

void PointMatchPanel::reset()
{
    if (m_engine && m_engine->isRunning())
        m_engine->stop();
    m_table->setRowCount(0);
    m_finishedCount = 0;
    m_progress->setValue(0);
    m_current->setText("就绪");
    m_summary->clear();
    m_btnStart->setEnabled(true);
    m_btnStop->setEnabled(false);
    m_btnPause->setText("暂停");
    m_btnPause->setEnabled(false);
    refreshLinkStatus();
}

// ================= 控制 =================

void PointMatchPanel::onStart()
{
    if (!m_engine || m_engine->isRunning()) return;
    if (!DBManager::instance().isProjectOpen()) {
        QMessageBox::information(this, "自动对点", "请先打开工程！");
        return;
    }
    if (!m_engine->isLinkReady()) {
        QMessageBox::warning(this, "自动对点",
            "对点链路未就绪：\n"
            "1. 请先在「主站模拟」tab 连接 104；\n"
            "2. 请启动「装置模拟」61850 服务，并确保远动装置已接入。");
        return;
    }
    // 远动未接入 61850 时所有点都会超时：警告但允许继续（可能是在等接入）
    if (m_engine->serverClientCount() == 0) {
        if (QMessageBox::question(this, "自动对点",
                "当前 61850 服务没有在线 Client（远动可能未接入），对点将全部超时。\n仍要继续吗？",
                QMessageBox::Yes | QMessageBox::No) != QMessageBox::Yes)
            return;
    }

    m_table->setRowCount(0);
    m_finishedCount = 0;
    m_progress->setValue(0);
    m_summary->clear();
    m_startTime = QDateTime::currentDateTime();

    const QStringList scopeKeys = {"", "AUTO", "MANUAL", "UNMAPPED", "UNTESTED", "FAILED"};
    const QString scope = scopeKeys.value(m_scope->currentIndex());
    m_btnStart->setEnabled(false);
    m_btnStop->setEnabled(true);
    m_btnPause->setText("暂停");
    m_btnPause->setEnabled(true);
    m_engine->start(DBManager::instance().currentProjectId(),
                    scope, m_type->currentIndex(), m_testValue->value());
}

void PointMatchPanel::onStop()
{
    if (m_engine) m_engine->stop();
}

void PointMatchPanel::onPause()
{
    if (!m_engine || !m_engine->isRunning()) return;
    if (m_engine->isPaused()) {
        m_engine->resume();
        m_btnPause->setText("暂停");
    } else {
        m_engine->pause();
        m_btnPause->setText("继续");
    }
}

void PointMatchPanel::onConfig()
{
    if (!DBManager::instance().isProjectOpen()) {
        QMessageBox::information(this, "对点参数", "请先打开工程！");
        return;
    }
    PointMatchConfigDialog dlg(this);
    dlg.exec();
}

void PointMatchPanel::onExport()
{
    if (m_table->rowCount() == 0) {
        QMessageBox::information(this, "导出结果", "暂无对点结果，请先执行对点。");
        return;
    }
    const QString lastDir = QSettings().value("LastOpenDir", QDir::homePath()).toString();
    const QString savePath = QFileDialog::getSaveFileName(
        this, "导出对点结果", lastDir + "/对点结果.xlsx", "Excel文件(*.xlsx)");
    if (savePath.isEmpty()) return;
    XlsxParser::exportDataTable(savePath, m_table);
    QSettings().setValue("LastOpenDir", QFileInfo(savePath).absolutePath());
    QMessageBox::information(this, "导出结果", "对点结果已导出。");
}

// ================= 进度与结果 =================

void PointMatchPanel::onTableDoubleClicked(int row, int)
{
    if (!m_table->item(row, 0)) return;
    if (m_engine && m_engine->isRunning()) {
        QMessageBox::information(this, "单点重测", "请先停止当前对点，再双击重测单点。");
        return;
    }
    const int mappingId = m_table->item(row, 0)->data(Qt::UserRole).toInt();
    if (mappingId <= 0) return;

    // 单点重测：结果会追加到结果表
    if (DBManager::instance().isProjectOpen())
        m_engine->retest(DBManager::instance().currentProjectId(),
                         mappingId, m_testValue->value());
}

void PointMatchPanel::onPointStarted(int index, int total, const QString &name)
{
    m_progress->setRange(0, total);
    m_progress->setValue(index - 1);

    // 剩余时间预估：按已用时长外推
    QString text = QString("[%1/%2] %3").arg(index).arg(total).arg(name);
    if (index > 0 && m_startTime.isValid()) {
        const qint64 elapsedMs = m_startTime.msecsTo(QDateTime::currentDateTime());
        const qint64 remainSec = elapsedMs * (total - index + 1) / qMax(1, index) / 1000;
        text += QString("  剩余约 %1s").arg(remainSec);
    }
    m_current->setText(text);
}

void PointMatchPanel::onPointFinished(const PtmResult &r)
{
    appendRow(r);
    m_finishedCount++;
    m_progress->setValue(m_finishedCount);
}

void PointMatchPanel::onFinished(int total, int pass, int fail)
{
    m_btnStart->setEnabled(true);
    m_btnStop->setEnabled(false);
    m_btnPause->setText("暂停");
    m_btnPause->setEnabled(false);
    m_current->setText("完成");

    const double rate = total > 0 ? 100.0 * pass / total : 0.0;
    QString elapsed = "—";
    if (m_startTime.isValid()) {
        elapsed = QString::number(m_startTime.secsTo(QDateTime::currentDateTime())) + "s";
    }
    m_summary->setText(QString("共 %1 点，通过 %2，失败 %3，通过率 %4%，耗时 %5")
        .arg(total).arg(pass).arg(fail).arg(rate, 0, 'f', 1).arg(elapsed));
}

void PointMatchPanel::refreshLinkStatus()
{
    if (!m_engine) return;
    const bool c104 = m_engine->link104Connected();
    const bool srv = m_engine->serverRunning();

    m_lblLink104->setText(QString("104：%1").arg(c104 ? "已连接" : "未连接"));
    m_lblLink104->setStyleSheet(c104 ? "color: green; font-weight: bold;"
                                     : "color: red;");
    m_lblLink61850->setText(QString("61850服务：%1").arg(srv ? "运行中" : "已停止"));
    m_lblLink61850->setStyleSheet(srv ? "color: green; font-weight: bold;"
                                      : "color: red;");
    m_lblLinkClient->setText(QString("Client：%1").arg(m_engine->serverClientCount()));
    m_lblLinkReport->setText(QString("Report：%1").arg(m_engine->serverReportCount()));
}

void PointMatchPanel::appendRow(const PtmResult &r)
{
    const int row = m_table->rowCount();
    m_table->insertRow(row);

    auto *stItem = new QTableWidgetItem(r.status);
    if (r.status == "PASS") stItem->setForeground(Qt::darkGreen);
    else if (r.status == "TIMEOUT") stItem->setForeground(Qt::darkYellow);
    else stItem->setForeground(Qt::red);

    auto *noItem = new QTableWidgetItem(QString::number(row + 1));
    noItem->setData(Qt::UserRole, r.mappingId);   // 单点重测用
    m_table->setItem(row, 0, noItem);
    m_table->setItem(row, 1, stItem);
    m_table->setItem(row, 2, new QTableWidgetItem(r.name));
    m_table->setItem(row, 3, new QTableWidgetItem(r.ioa > 0 ? QString::number(r.ioa) : ""));
    m_table->setItem(row, 4, new QTableWidgetItem(r.ref));
    m_table->setItem(row, 5, new QTableWidgetItem(r.sent));
    m_table->setItem(row, 6, new QTableWidgetItem(r.recv));
    m_table->setItem(row, 7, new QTableWidgetItem(r.error > 0 ? QString::number(r.error, 'f', 2) : ""));
    m_table->setItem(row, 8, new QTableWidgetItem(r.reason));

    m_table->resizeColumnsToContents();
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->scrollToBottom();
}
