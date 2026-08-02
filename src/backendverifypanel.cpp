#include "backendverifypanel.h"

#include "dbmanager.h"
#include "parser/xlsxparser.h"

#include <QPushButton>
#include <QLabel>
#include <QDoubleSpinBox>
#include <QSpinBox>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QHeaderView>
#include <QFileDialog>
#include <QFileInfo>
#include <QSettings>
#include <QDir>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QMessageBox>
#include <QDebug>

BackendVerifyPanel::BackendVerifyPanel(QWidget *parent)
    : QWidget(parent)
{
    m_btnImport = new QPushButton("导入告警记录", this);
    m_btnVerify = new QPushButton("开始比对", this);
    m_btnExport = new QPushButton("导出比对结果", this);
    m_nameThreshold = new QDoubleSpinBox(this);
    m_nameThreshold->setRange(0.0, 1.0);
    m_nameThreshold->setDecimals(2);
    m_nameThreshold->setSingleStep(0.05);
    m_nameThreshold->setValue(0.5);
    m_timeWindow = new QSpinBox(this);
    m_timeWindow->setRange(1, 3600);
    m_timeWindow->setSuffix(" 秒");
    m_timeWindow->setValue(60);

    m_fileStatus = new QLabel("未导入告警文件", this);
    m_summary = new QLabel(this);
    m_summary->setStyleSheet("font-weight: bold;");

    m_eventTable = new QTableWidget(this);
    m_eventTable->setColumnCount(8);
    m_eventTable->setHorizontalHeaderLabels(
        {"时间", "等级", "厂站", "间隔", "装置", "告警对象", "告警动作", "序号"});
    m_eventTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_eventTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_eventTable->setAlternatingRowColors(true);
    m_eventTable->horizontalHeader()->setStretchLastSection(true);
    m_eventTable->verticalHeader()->setVisible(false);

    m_resultTable = new QTableWidget(this);
    m_resultTable->setColumnCount(9);
    m_resultTable->setHorizontalHeaderLabels(
        {"结果", "点名称", "IOA", "发送值", "发送时间", "后台时间", "后台对象", "后台动作", "备注"});
    m_resultTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_resultTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_resultTable->setAlternatingRowColors(true);
    m_resultTable->horizontalHeader()->setStretchLastSection(true);
    m_resultTable->verticalHeader()->setVisible(false);

    auto *ctlRow = new QHBoxLayout;
    ctlRow->addWidget(m_btnImport);
    ctlRow->addWidget(m_btnVerify);
    ctlRow->addWidget(m_btnExport);
    ctlRow->addStretch();
    ctlRow->addWidget(new QLabel("名称阈值:", this));
    ctlRow->addWidget(m_nameThreshold);
    ctlRow->addWidget(new QLabel("时间窗:", this));
    ctlRow->addWidget(m_timeWindow);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addLayout(ctlRow);
    layout->addWidget(m_fileStatus);
    layout->addWidget(m_eventTable, 1);
    layout->addWidget(new QLabel("比对结果（装置发送 vs 后台显示）", this));
    layout->addWidget(m_resultTable, 2);
    layout->addWidget(m_summary);

    connect(m_btnImport, &QPushButton::clicked, this, &BackendVerifyPanel::onImport);
    connect(m_btnVerify, &QPushButton::clicked, this, &BackendVerifyPanel::onVerify);
    connect(m_btnExport, &QPushButton::clicked, this, &BackendVerifyPanel::onExport);
}

void BackendVerifyPanel::reset()
{
    m_events.clear();
    m_filePath.clear();
    m_fileStatus->setText("未导入告警文件");
    m_eventTable->setRowCount(0);
    m_resultTable->setRowCount(0);
    m_summary->clear();
}

void BackendVerifyPanel::onImport()
{
    if (!DBManager::instance().isProjectOpen()) {
        QMessageBox::information(this, "导入告警记录", "请先打开工程！");
        return;
    }
    const QString lastDir = QSettings().value("LastOpenDir", QDir::homePath()).toString();
    const QString path = QFileDialog::getOpenFileName(
        this, "导入告警记录文件", lastDir, "告警记录(*.csv *.txt *.xlsx);;所有文件(*.*)");
    if (path.isEmpty()) return;

    HistoryEventParser parser;
    QString err;
    if (!parser.parse(path, &err)) {
        QMessageBox::warning(this, "导入告警记录",
            QString("解析失败：%1").arg(err));
        return;
    }

    m_events = parser.events();
    m_filePath = path;
    m_fileStatus->setText(QString("文件：%1（编码 %2，共 %3 条）")
        .arg(QFileInfo(path).fileName()).arg(parser.encoding()).arg(m_events.size()));
    refreshEventTable();
    QSettings().setValue("LastOpenDir", QFileInfo(path).absolutePath());
    QMessageBox::information(this, "导入告警记录",
        QString("已导入 %1 条告警记录。").arg(m_events.size()));
}

void BackendVerifyPanel::onVerify()
{
    if (m_events.isEmpty()) {
        QMessageBox::information(this, "后台比对", "请先导入告警记录文件！");
        return;
    }
    if (!DBManager::instance().isProjectOpen()) {
        QMessageBox::information(this, "后台比对", "请先打开工程！");
        return;
    }

    const auto mappings = DBManager::instance().loadPointMappings(
        DBManager::instance().currentProjectId());
    const auto results = BackendVerifier::verify(
        m_events, mappings, m_nameThreshold->value(), m_timeWindow->value());

    refreshResultTable(results);

    int pass = 0, suspect = 0, notFound = 0;
    for (const auto &r : results) {
        if (r.status == "PASS") pass++;
        else if (r.status == "SUSPECT") suspect++;
        else notFound++;
    }
    m_summary->setText(QString("已测 %1 点：一致 %2，可疑 %3，未找到 %4，一致率 %5%")
        .arg(results.size()).arg(pass).arg(suspect).arg(notFound)
        .arg(results.isEmpty() ? 0.0 : 100.0 * pass / results.size(), 0, 'f', 1));
}

void BackendVerifyPanel::onExport()
{
    if (m_resultTable->rowCount() == 0) {
        QMessageBox::information(this, "导出比对结果", "暂无比对结果，请先导入告警并比对。");
        return;
    }
    const QString lastDir = QSettings().value("LastOpenDir", QDir::homePath()).toString();
    const QString savePath = QFileDialog::getSaveFileName(
        this, "导出比对结果", lastDir + "/后台比对结果.xlsx", "Excel文件(*.xlsx)");
    if (savePath.isEmpty()) return;
    XlsxParser::exportDataTable(savePath, m_resultTable);
    QSettings().setValue("LastOpenDir", QFileInfo(savePath).absolutePath());
    QMessageBox::information(this, "导出比对结果", "比对结果已导出。");
}

void BackendVerifyPanel::refreshEventTable()
{
    m_eventTable->setRowCount(0);
    for (const auto &e : m_events) {
        const int row = m_eventTable->rowCount();
        m_eventTable->insertRow(row);
        m_eventTable->setItem(row, 0,
            new QTableWidgetItem(e.time.toString("yyyy-MM-dd HH:mm:ss.zzz")));
        m_eventTable->setItem(row, 1, new QTableWidgetItem(e.level));
        m_eventTable->setItem(row, 2, new QTableWidgetItem(e.station));
        m_eventTable->setItem(row, 3, new QTableWidgetItem(e.bay));
        m_eventTable->setItem(row, 4, new QTableWidgetItem(e.device));
        m_eventTable->setItem(row, 5, new QTableWidgetItem(e.object));
        m_eventTable->setItem(row, 6, new QTableWidgetItem(e.action));
        m_eventTable->setItem(row, 7, new QTableWidgetItem(QString::number(e.seq)));
    }
    m_eventTable->resizeColumnsToContents();
    m_eventTable->horizontalHeader()->setStretchLastSection(true);
}

void BackendVerifyPanel::refreshResultTable(const QVector<BackendVerifyResult> &results)
{
    m_resultTable->setRowCount(0);
    for (const auto &r : results) {
        const int row = m_resultTable->rowCount();
        m_resultTable->insertRow(row);

        auto *stItem = new QTableWidgetItem(r.status);
        if (r.status == "PASS") stItem->setForeground(Qt::darkGreen);
        else if (r.status == "SUSPECT") stItem->setForeground(QColor(255, 140, 0));
        else stItem->setForeground(Qt::red);
        m_resultTable->setItem(row, 0, stItem);
        m_resultTable->setItem(row, 1, new QTableWidgetItem(r.name));
        m_resultTable->setItem(row, 2, new QTableWidgetItem(r.ioa > 0 ? QString::number(r.ioa) : ""));
        m_resultTable->setItem(row, 3, new QTableWidgetItem(r.sent));
        m_resultTable->setItem(row, 4, new QTableWidgetItem(
            r.sentTime.isValid() ? r.sentTime.toLocalTime().toString("yyyy-MM-dd HH:mm:ss") : ""));
        m_resultTable->setItem(row, 5, new QTableWidgetItem(
            r.backendTime.isValid() ? r.backendTime.toString("yyyy-MM-dd HH:mm:ss.zzz") : ""));
        m_resultTable->setItem(row, 6, new QTableWidgetItem(r.backendObject));
        m_resultTable->setItem(row, 7, new QTableWidgetItem(r.backendAction));
        m_resultTable->setItem(row, 8, new QTableWidgetItem(r.note));
    }
    m_resultTable->resizeColumnsToContents();
    m_resultTable->horizontalHeader()->setStretchLastSection(true);
}
