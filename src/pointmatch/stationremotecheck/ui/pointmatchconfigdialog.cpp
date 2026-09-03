#include "pointmatchconfigdialog.h"

#include "store/facade/dbmanager.h"

#include <QDoubleSpinBox>
#include <QSpinBox>
#include <QCheckBox>
#include <QPushButton>
#include <QFormLayout>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QDialogButtonBox>
#include <QMessageBox>

PointMatchConfigDialog::PointMatchConfigDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle("自动对点参数设置");
    setFixedWidth(360);

    m_ycThreshold = new QDoubleSpinBox(this);
    m_ycThreshold->setRange(0.0, 100.0);
    m_ycThreshold->setDecimals(2);
    m_ycThreshold->setSuffix(" %");

    m_timeTol = new QSpinBox(this);
    m_timeTol->setRange(0, 3600);
    m_timeTol->setSuffix(" 秒");

    m_quality = new QCheckBox("接收值品质必须为 GOOD（IV/BAD 判失败）", this);

    m_timeout = new QSpinBox(this);
    m_timeout->setRange(100, 600000);
    m_timeout->setSingleStep(500);
    m_timeout->setSuffix(" ms");

    m_retry = new QSpinBox(this);
    m_retry->setRange(0, 10);

    m_sendInterval = new QSpinBox(this);
    m_sendInterval->setRange(0, 60000);
    m_sendInterval->setSingleStep(50);
    m_sendInterval->setSuffix(" ms");

    // 未配置时使用默认值（与 PointMatchConfig 一致）
    if (DBManager::instance().isProjectOpen()) {
        const PointMatchConfig cfg = DBManager::instance().loadPointMatchConfig(
            DBManager::instance().currentProjectId());
        m_ycThreshold->setValue(cfg.ycErrorThresholdPct);
        m_timeTol->setValue(cfg.timeToleranceSec);
        m_quality->setChecked(cfg.requireQualityGood);
        m_timeout->setValue(cfg.timeoutMs);
        m_retry->setValue(cfg.retryCount);
        m_sendInterval->setValue(cfg.sendIntervalMs);
    } else {
        m_ycThreshold->setValue(0.5);
        m_timeTol->setValue(2);
        m_quality->setChecked(true);
        m_timeout->setValue(5000);
        m_retry->setValue(1);
        m_sendInterval->setValue(200);
    }

    auto *form = new QFormLayout;
    form->addRow("遥测误差阈值:", m_ycThreshold);
    form->addRow("时标允差:", m_timeTol);
    form->addRow("品质要求:", m_quality);
    form->addRow("单点超时:", m_timeout);
    form->addRow("失败重试次数:", m_retry);
    form->addRow("相邻点发送间隔:", m_sendInterval);

    auto *btnBox = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(btnBox, &QDialogButtonBox::accepted, this, &PointMatchConfigDialog::onSave);
    connect(btnBox, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto *layout = new QVBoxLayout(this);
    layout->addLayout(form);
    layout->addWidget(btnBox);
}

void PointMatchConfigDialog::onSave()
{
    if (!DBManager::instance().isProjectOpen()) {
        QMessageBox::warning(this, "对点参数", "请先打开工程！");
        return;
    }

    PointMatchConfig cfg;
    cfg.ycErrorThresholdPct = m_ycThreshold->value();
    cfg.timeToleranceSec    = m_timeTol->value();
    cfg.requireQualityGood  = m_quality->isChecked();
    cfg.timeoutMs           = m_timeout->value();
    cfg.retryCount          = m_retry->value();
    cfg.sendIntervalMs      = m_sendInterval->value();

    if (!DBManager::instance().savePointMatchConfig(
            DBManager::instance().currentProjectId(), cfg)) {
        QMessageBox::warning(this, "对点参数", "保存失败，请查看日志。");
        return;
    }
    accept();
}
