#include "pointmatchpanel.h"

#include "pointmatchengine.h"
#include "dbmanager.h"

#include <QComboBox>
#include <QPushButton>
#include <QProgressBar>
#include <QLabel>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QHeaderView>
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

    m_btnStart = new QPushButton("开始对点", this);
    m_btnStop = new QPushButton("停止", this);
    m_btnStop->setEnabled(false);

    m_progress = new QProgressBar(this);
    m_progress->setRange(0, 100);
    m_progress->setValue(0);
    m_current = new QLabel("就绪", this);
    m_summary = new QLabel(this);
    m_summary->setStyleSheet("font-weight: bold;");

    m_table = new QTableWidget(this);
    m_table->setColumnCount(7);
    m_table->setHorizontalHeaderLabels(
        {"序号", "状态", "点名称", "发送值", "接收值", "误差(%)", "原因"});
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
    cfgRow->addStretch();
    cfgRow->addWidget(m_btnStart);
    cfgRow->addWidget(m_btnStop);

    auto *statusRow = new QHBoxLayout;
    statusRow->addWidget(m_progress, 1);
    statusRow->addWidget(m_current);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addLayout(cfgRow);
    layout->addLayout(statusRow);
    layout->addWidget(m_table, 1);
    layout->addWidget(m_summary);

    connect(m_btnStart, &QPushButton::clicked, this, &PointMatchPanel::onStart);
    connect(m_btnStop, &QPushButton::clicked, this, &PointMatchPanel::onStop);
    connect(m_engine, &PointMatchEngine::pointStarted,
            this, &PointMatchPanel::onPointStarted);
    connect(m_engine, &PointMatchEngine::pointFinished,
            this, &PointMatchPanel::onPointFinished);
    connect(m_engine, &PointMatchEngine::finished,
            this, &PointMatchPanel::onFinished);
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
}

void PointMatchPanel::onStart()
{
    if (!m_engine || m_engine->isRunning()) return;

    // 链路就绪检查：104 已连接 + 61850 服务运行（远动需接入 B 网）
    if (!m_engine->isLinkReady()) {
        QMessageBox::warning(this, "自动对点",
            "对点链路未就绪：\n"
            "1. 请先在「主站模拟」tab 连接 104；\n"
            "2. 请启动「装置模拟」61850 服务，并确保远动装置已接入。");
        return;
    }
    if (!DBManager::instance().isProjectOpen()) {
        QMessageBox::information(this, "自动对点", "请先打开工程！");
        return;
    }

    m_table->setRowCount(0);
    m_finishedCount = 0;
    m_progress->setValue(0);
    m_summary->clear();

    // 显式映射范围：全部/AUTO/MANUAL/UNMAPPED/仅未测/仅失败（复测失败点、断点续测）
    const QStringList scopeKeys = {"", "AUTO", "MANUAL", "UNMAPPED", "UNTESTED", "FAILED"};
    const QString scope = scopeKeys.value(m_scope->currentIndex());
    m_btnStart->setEnabled(false);
    m_btnStop->setEnabled(true);
    m_engine->start(DBManager::instance().currentProjectId(), scope, m_type->currentIndex());
}

void PointMatchPanel::onStop()
{
    if (m_engine) m_engine->stop();
}

void PointMatchPanel::onPointStarted(int index, int total, const QString &name)
{
    m_progress->setRange(0, total);
    m_progress->setValue(index - 1);
    m_current->setText(QString("[%1/%2] %3").arg(index).arg(total).arg(name));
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
    m_current->setText("完成");
    const double rate = total > 0 ? 100.0 * pass / total : 0.0;
    m_summary->setText(QString("共 %1 点，通过 %2，失败 %3，通过率 %4%")
        .arg(total).arg(pass).arg(fail).arg(rate, 0, 'f', 1));
}

void PointMatchPanel::appendRow(const PtmResult &r)
{
    const int row = m_table->rowCount();
    m_table->insertRow(row);

    auto *stItem = new QTableWidgetItem(r.status);
    if (r.status == "PASS") stItem->setForeground(Qt::darkGreen);
    else if (r.status == "TIMEOUT") stItem->setForeground(Qt::darkYellow);
    else stItem->setForeground(Qt::red);

    m_table->setItem(row, 0, new QTableWidgetItem(QString::number(row + 1)));
    m_table->setItem(row, 1, stItem);
    m_table->setItem(row, 2, new QTableWidgetItem(r.name));
    m_table->setItem(row, 3, new QTableWidgetItem(r.sent));
    m_table->setItem(row, 4, new QTableWidgetItem(r.recv));
    m_table->setItem(row, 5, new QTableWidgetItem(r.error > 0 ? QString::number(r.error, 'f', 2) : ""));
    m_table->setItem(row, 6, new QTableWidgetItem(r.reason));

    m_table->resizeColumnsToContents();
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->scrollToBottom();
}
