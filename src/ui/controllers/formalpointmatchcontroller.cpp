#include "formalpointmatchcontroller.h"

#include "app/mainwindow.h"
#include "core/dbmanager.h"
#include "simu104controller.h"
#include "simu61850controller.h"
#include "ui_mainwindow.h"

#include <QHeaderView>
#include <QMessageBox>
#include <QTableWidget>
#include <QTimer>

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
                                   QStringLiteral("遥测")});
    ui->cmb_formal_status->addItems({QStringLiteral("全部"), QStringLiteral("模型已更新"),
                                     QStringLiteral("异常"), QStringLiteral("暂停期间收到")});
    ui->tbw_formal_result->setColumnCount(11);
    ui->tbw_formal_result->setHorizontalHeaderLabels({
        QStringLiteral("序号"), QStringLiteral("时间"), QStringLiteral("类型"),
        QStringLiteral("IOA"), QStringLiteral("主站点名称"), QStringLiteral("接收值"),
        QStringLiteral("转换值"), QStringLiteral("IED"), QStringLiteral("61850 Reference"),
        QStringLiteral("状态"), QStringLiteral("说明")});
    ui->tbw_formal_result->setSelectionBehavior(QAbstractItemView::SelectRows);
    ui->tbw_formal_result->setEditTriggers(QAbstractItemView::NoEditTriggers);
    ui->tbw_formal_result->setAlternatingRowColors(true);
    ui->tbw_formal_result->verticalHeader()->setVisible(false);
    ui->tbw_formal_result->horizontalHeader()->setStretchLastSection(true);

    connect(ui->btn_formal_start, &QPushButton::clicked,
            this, &FormalPointMatchController::onStart);
    connect(ui->btn_formal_pause, &QPushButton::clicked,
            this, &FormalPointMatchController::onPause);
    connect(ui->btn_formal_stop, &QPushButton::clicked,
            this, &FormalPointMatchController::onStop);
    connect(ui->btn_formal_clear, &QPushButton::clicked,
            this, &FormalPointMatchController::onClear);
    connect(m_engine, &FormalPointMatchEngine::pointProcessed,
            this, &FormalPointMatchController::onPointProcessed);
    connect(m_engine, &FormalPointMatchEngine::stateChanged, this,
            [this](const QString &state) {
        ui->lbl_formal_runstatus->setText(QStringLiteral("转发状态：%1").arg(state));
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
    reset();
}

void FormalPointMatchController::reset()
{
    m_engine->stop();
    m_engine->setMappings({});
    m_receivedCount = 0;
    m_updatedCount = 0;
    m_failedCount = 0;
    m_pointCount = 0;
    m_rowByMappingId.clear();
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
    populatePointTable(points);
}

void FormalPointMatchController::handleAllChannelsDisconnected()
{
    m_engine->stop();
    ui->lbl_formal_runstatus->setText(QStringLiteral("转发状态：已停止（通道断开）"));
}

void FormalPointMatchController::onStart()
{
    reloadMappings();
    QString error;
    if (!m_engine->start(&error)) {
        QMessageBox::warning(m_window, QStringLiteral("无法开始主厂站自动对点"), error);
        return;
    }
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
    ui->tbw_formal_result->setRowCount(0);
    updateSummary();
}

void FormalPointMatchController::onPointProcessed(const FormalPointMatchResult &result)
{
    ++m_receivedCount;
    if (result.status == QLatin1String("UPDATED"))
        ++m_updatedCount;
    else
        ++m_failedCount;
    updateSummary();

    if (!matchesFilter(result))
        return;

    QTableWidget *table = ui->tbw_formal_result;
    int row = m_rowByMappingId.value(result.mappingId, -1);
    if (row < 0) {
        // 未知 IOA 或无法唯一映射的数据没有 mappingId，作为异常记录追加。
        row = table->rowCount();
        table->insertRow(row);
    }
    updateResultRow(row, result);
    table->scrollToBottom();
}

void FormalPointMatchController::populatePointTable(
    const QVector<FormalPointRecord> &points)
{
    QTableWidget *table = ui->tbw_formal_result;
    table->setUpdatesEnabled(false);
    table->setRowCount(0);
    m_rowByMappingId.clear();
    m_pointCount = points.size();

    for (const FormalPointRecord &point : points) {
        const int row = table->rowCount();
        table->insertRow(row);
        if (point.mappingId > 0)
            m_rowByMappingId.insert(point.mappingId, row);

        const bool executable = point.mappingCount == 1 && point.mappingId > 0
            && point.rcdPointId > 0 && point.scdPointId > 0
            && point.masterIoa > 0 && !point.scdReference.trimmed().isEmpty()
            && (point.masterPointType == PointType::YX
                || point.masterPointType == PointType::YC)
            && point.mappingStatus.compare(QStringLiteral("UNMAPPED"),
                                           Qt::CaseInsensitive) != 0;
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
        else
            unavailableReason = QStringLiteral("点类型不受支持或映射已失效");
        const QStringList cells{
            QString::number(row + 1), QString(), pointTypeText(point.masterPointType),
            point.masterIoa > 0 ? QString::number(point.masterIoa) : QString(),
            point.masterPointName, QString(), QString(), point.iedName,
            point.scdReference,
            executable ? QStringLiteral("待接收") : QStringLiteral("不可转发"),
            executable ? QString() : unavailableReason};
        for (int column = 0; column < cells.size(); ++column) {
            auto *item = new QTableWidgetItem(cells.at(column));
            item->setData(Qt::UserRole, point.mappingId);
            item->setData(Qt::UserRole + 1, point.masterPointId);
            table->setItem(row, column, item);
        }
    }

    table->setUpdatesEnabled(true);
    ui->lbl_formal_summary->setText(
        QStringLiteral("点表 %1 点；收到 %2 点，模型已更新 %3 点，异常 %4 点")
            .arg(points.size()).arg(m_receivedCount)
            .arg(m_updatedCount).arg(m_failedCount));
}

void FormalPointMatchController::updateResultRow(
    int row, const FormalPointMatchResult &result)
{
    QTableWidget *table = ui->tbw_formal_result;
    const QStringList cells{
        result.mappingId > 0 ? QString::number(row + 1) : QString::number(result.sequence),
        result.timestamp.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz")),
        pointTypeText(result.pointType), QString::number(result.ioa),
        result.pointName, result.receivedValue, result.convertedValue,
        result.iedName, result.reference, statusText(result.status), result.reason};
    for (int column = 0; column < cells.size(); ++column) {
        QTableWidgetItem *item = table->item(row, column);
        if (!item) {
            item = new QTableWidgetItem;
            table->setItem(row, column, item);
        }
        item->setText(cells.at(column));
        item->setData(Qt::UserRole, result.mappingId);
    }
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
        QStringLiteral("点表 %1 点；收到 %2 点，模型已更新 %3 点，异常 %4 点")
            .arg(m_pointCount).arg(m_receivedCount)
            .arg(m_updatedCount).arg(m_failedCount));
}

bool FormalPointMatchController::matchesFilter(const FormalPointMatchResult &result) const
{
    const int typeIndex = ui->cmb_formal_type->currentIndex();
    if (typeIndex == 1 && result.pointType != PointType::YX)
        return false;
    if (typeIndex == 2 && result.pointType != PointType::YC)
        return false;

    const int statusIndex = ui->cmb_formal_status->currentIndex();
    if (statusIndex == 1 && result.status != QLatin1String("UPDATED"))
        return false;
    if (statusIndex == 2 && (result.status == QLatin1String("UPDATED")
                             || result.status == QLatin1String("PAUSED")))
        return false;
    if (statusIndex == 3 && result.status != QLatin1String("PAUSED"))
        return false;
    return true;
}

QString FormalPointMatchController::pointTypeText(int pointType)
{
    return pointType == PointType::YX ? QStringLiteral("遥信")
         : pointType == PointType::YC ? QStringLiteral("遥测")
                                      : QStringLiteral("未知");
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
