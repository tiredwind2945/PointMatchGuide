#include "iec104clientdialog.h"
#include "ui_iec104clientdialog.h"

#include "dbtypes.h"
#include "dbmanager.h"
#include "iec104/iec104defs.h"
#include "xlsxparser.h"
#include "rcdparser.h"

#include <QFileDialog>
#include <QFileInfo>
#include <QSettings>
#include <QDir>
#include <QApplication>
#include <QInputDialog>
#include <QMessageBox>
#include <QHeaderView>
#include <QDateTime>

Iec104ClientDialog::Iec104ClientDialog(QWidget *parent)
    : QDialog(parent)
    , ui(std::make_unique<Ui::Iec104ClientDialog>())
{
    ui->setupUi(this);

    // 允许最小化/最大化窗口
    setWindowFlag(Qt::WindowMinimizeButtonHint, true);
    setWindowFlag(Qt::WindowMaximizeButtonHint, true);

    ui->table_points->setColumnCount(5);
    ui->table_points->setHorizontalHeaderLabels(
        {QStringLiteral("IOA"), QStringLiteral("名称"), QStringLiteral("类型"),
         QStringLiteral("值"), QStringLiteral("品质")});
    ui->table_points->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    ui->table_points->setSelectionBehavior(QAbstractItemView::SelectRows);
    ui->table_points->setEditTriggers(QAbstractItemView::NoEditTriggers);
    ui->table_points->setAlternatingRowColors(true);

    ui->rdo_yk_close->setChecked(true);

    m_statusTimer.setInterval(1000);
    connect(&m_statusTimer, &QTimer::timeout, this, &Iec104ClientDialog::updateStatus);
    m_statusTimer.start();

    connect(ui->btn_connect, &QPushButton::clicked, this, &Iec104ClientDialog::onConnect);
    connect(ui->btn_disconnect, &QPushButton::clicked, this, &Iec104ClientDialog::onDisconnect);
    connect(ui->btn_gi, &QPushButton::clicked, this, &Iec104ClientDialog::onGI);
    connect(ui->btn_timesync, &QPushButton::clicked, this, &Iec104ClientDialog::onTimeSync);
    connect(ui->btn_yk_test, &QPushButton::clicked, this, &Iec104ClientDialog::onRemoteTest);
    connect(ui->btn_import, &QPushButton::clicked,
            this, &Iec104ClientDialog::onImport);
    connect(ui->btn_import_project, &QPushButton::clicked,
            this, &Iec104ClientDialog::onImportProject);
    connect(ui->btn_send_yx, &QPushButton::clicked, this, &Iec104ClientDialog::onSendYx);
    connect(ui->btn_send_yc, &QPushButton::clicked, this, &Iec104ClientDialog::onSendYc);
    connect(ui->btn_remove, &QPushButton::clicked, this, &Iec104ClientDialog::onRemovePoint);
    connect(ui->btn_close, &QPushButton::clicked, this, &QDialog::accept);
    connect(ui->table_points, &QTableWidget::cellDoubleClicked,
            this, &Iec104ClientDialog::onRowDoubleClicked);
    // 筛选/搜索联动点表显示
    connect(ui->cmb_filter, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int) { applyFilter(); });
    connect(ui->le_search, &QLineEdit::textChanged,
            this, [this](const QString &) { applyFilter(); });

    connect(&m_client, &Iec104Client::stateChanged,
            this, &Iec104ClientDialog::onClientStateChanged);
    connect(&m_client, &Iec104Client::eventOccurred,
            this, &Iec104ClientDialog::onClientEvent);
    connect(&m_client, &Iec104Client::commandFinished,
            this, &Iec104ClientDialog::onCommandFinished);
    connect(&m_client, &Iec104Client::yxDataReceived,
            this, &Iec104ClientDialog::onYXReceived);
    connect(&m_client, &Iec104Client::ycDataReceived,
            this, &Iec104ClientDialog::onYCReceived);
    connect(&m_client, &Iec104Client::generalInterrogationComplete,
            this, &Iec104ClientDialog::onGIComplete);

    onClientStateChanged(Iec104Client::Disconnected);
    refreshTable();
    updateConnectEnabled();
}

Iec104ClientDialog::~Iec104ClientDialog() = default;

void Iec104ClientDialog::onConnect()
{
    const QString ip = ui->le_ip->text().trimmed();
    if (ip.isEmpty()) {
        QMessageBox::warning(this, "连接", "请输入远动 IP。");
        return;
    }
    m_client.setAsduAddr(static_cast<quint16>(ui->sp_asdu->value()));
    m_client.connectTo(ip, ui->sp_port->value());
}

void Iec104ClientDialog::onDisconnect()
{
    m_client.disconnect();
}

void Iec104ClientDialog::onGI()
{
    if (!m_client.isConnected()) {
        QMessageBox::information(this, "总召", "请先建立104连接。");
        return;
    }
    m_client.sendGeneralInterrogation();
}

void Iec104ClientDialog::onTimeSync()
{
    if (!m_client.isConnected()) {
        QMessageBox::information(this, "对时", "请先建立104连接。");
        return;
    }
    m_client.sendClockSync();
}

void Iec104ClientDialog::onRemoteTest()
{
    if (!m_client.isConnected()) {
        QMessageBox::information(this, "遥控测试", "请先建立104连接。");
        return;
    }
    if (m_client.isCommandBusy()) {
        // 防连点：上一条选择/执行尚未确认时拒绝再次下发，避免重复执行
        QMessageBox::warning(this, "遥控测试", "命令通道繁忙，请等待上一条命令确认完成。");
        return;
    }
    const quint32 ioa = static_cast<quint32>(ui->sp_yk_ioa->value());
    const bool close = ui->rdo_yk_close->isChecked();
    // 自动串联 选择→执行（客户端内部状态机，选择确认后才发执行）
    if (!m_client.sendRemoteControl(ioa, close)) {
        QMessageBox::warning(this, "遥控测试", "遥控命令未发出（未连接或命令通道繁忙）。");
        return;
    }
    appendEvent(QString("遥控测试发送 IOA=%1 %2（选择+执行）")
                    .arg(ioa).arg(close ? "控合" : "控分"));
}

void Iec104ClientDialog::onImport()
{
    const QString lastDir = QSettings().value("LastOpenDir", QDir::homePath()).toString();
    const QString path = QFileDialog::getOpenFileName(this, "选择点表",
                                                      lastDir,
                                                      "点表文件(*.rcd *.xlsx)");
    if (path.isEmpty())
        return;

    const QString ext = QFileInfo(path).suffix().toLower();

    QApplication::setOverrideCursor(Qt::WaitCursor);
    bool ok = false;
    QString summary;
    if (ext == "rcd") {
        RcdParser parser;
        ok = parser.parse(path);
        if (ok) {
            QMap<int, ClientPoint> pts;
            const QVector<YXInfo> yxList = parser.yxList();
            const QVector<YCInfo> ycList = parser.ycList();
            for (const YXInfo &p : yxList) {
                ClientPoint pt;
                pt.type = PointType::YX;
                pt.yxOn = false;
                pt.name = p.des;
                const int ioa = normalize104Ioa(PointType::YX, p.yxNo);
                if (ioa > 0)
                    pts.insert(ioa, pt);
            }
            for (const YCInfo &p : ycList) {
                ClientPoint pt;
                pt.type = PointType::YC;
                pt.ycValue = 0.0f;
                pt.name = p.des;
                const int ioa = normalize104Ioa(PointType::YC, p.ycNo);
                if (ioa > 0)
                    pts.insert(ioa, pt);
            }
            summary = QString("已从RCD导入 %1 个遥信、%2 个遥测")
                          .arg(yxList.size()).arg(ycList.size());
            importPoints(pts, summary);
        }
    } else if (ext == "xlsx") {
        QList<XlsxPointEx> yxList, ycList, ykList;
        ok = XlsxParser::parseAll(path, &yxList, &ycList, &ykList);
        if (ok) {
            QMap<int, ClientPoint> pts;
            int ykCnt = 0;
            for (const XlsxPointEx &p : yxList) {
                ClientPoint pt;
                pt.type = PointType::YX;
                pt.yxOn = false;
                pt.name = p.signalName;
                const int ioa = normalize104Ioa(PointType::YX, p.id);
                if (ioa > 0)
                    pts.insert(ioa, pt);
            }
            for (const XlsxPointEx &p : ycList) {
                ClientPoint pt;
                pt.type = PointType::YC;
                pt.ycValue = 0.0f;
                pt.name = p.signalName;
                const int ioa = normalize104Ioa(PointType::YC, p.id);
                if (ioa > 0)
                    pts.insert(ioa, pt);
            }
            // 遥控点一并导入（供“遥控测试”参照）：IOA 取表头 104 通道起始位置 + 序号 - 1
            for (const XlsxPointEx &p : ykList) {
                ClientPoint pt;
                pt.type = PointType::YK;
                pt.name = p.signalName;
                const int ioa = p.startIoa > 0 ? p.startIoa + p.id - 1 : p.id;
                if (ioa > 0) {
                    pts.insert(ioa, pt);
                    ++ykCnt;
                }
            }
            summary = QString("已从Excel导入 %1 个遥信、%2 个遥测、%3 个遥控")
                          .arg(yxList.size()).arg(ycList.size()).arg(ykCnt);
            importPoints(pts, summary);
        }
    }
    QApplication::restoreOverrideCursor();

    if (!ok)
        QMessageBox::warning(this, "导入点表", "点表解析失败，请检查文件格式。");
    QSettings().setValue("LastOpenDir", QFileInfo(path).absolutePath());
}

void Iec104ClientDialog::onImportProject()
{
    if (!DBManager::instance().isProjectOpen()) {
        QMessageBox::warning(this, "导入点表",
                             "当前未打开工程，请先打开工程，或改用\u201C导入Excel点表\u201D。");
        return;
    }

    const int projectId = DBManager::instance().currentProjectId();
    const auto masterPts = DBManager::instance().loadMasterPoints(projectId);
    QMap<int, ClientPoint> pts;
    int yxCnt = 0, ycCnt = 0, ykCnt = 0;
    for (const MasterPointRecord &mp : masterPts) {
        ClientPoint pt;
        pt.yxOn = false;
        pt.ycValue = 0.0f;
        pt.name = mp.description;
        int ioa = 0;
        if (mp.pointType == PointType::YX || mp.pointType == PointType::YC) {
            pt.type = mp.pointType;
            ioa = normalize104Ioa(mp.pointType, mp.ioa);
        } else if (mp.pointType == PointType::YK || mp.pointType == PointType::YT) {
            // 遥控/遥调点作为"遥控测试"参照；仅收录已带 104 段地址的点
            ioa = normalize104Ioa(mp.pointType, mp.ioa);
            if (ioa < 0x6000)
                continue;
            pt.type = PointType::YK;
        } else {
            continue;
        }
        if (ioa <= 0)
            continue;
        pts.insert(ioa, pt);
        if (mp.pointType == PointType::YX) ++yxCnt;
        else if (mp.pointType == PointType::YC) ++ycCnt;
        else ++ykCnt;
    }

    importPoints(pts, QString("已从当前工程导入 %1 个遥信、%2 个遥测、%3 个遥控")
                      .arg(yxCnt).arg(ycCnt).arg(ykCnt));
}

void Iec104ClientDialog::onSendYx()
{
    const int ioa = selectedIoa();
    if (ioa <= 0 || !m_points.contains(ioa)) {
        QMessageBox::information(this, "发送遥信", "请先在点表中选择遥信点。");
        return;
    }
    const ClientPoint &pt = m_points.value(ioa);
    if (pt.type != PointType::YX) {
        QMessageBox::information(this, "发送遥信", "请选择遥信点。");
        return;
    }
    if (!m_client.isConnected()) {
        QMessageBox::warning(this, "发送遥信", "未连接，发送失败。");
        return;
    }
    m_client.sendYX(static_cast<quint32>(ioa), pt.yxOn);
    appendEvent(QString("发送遥信 IOA=%1 值=%2").arg(ioa).arg(pt.yxOn ? "合" : "分"));
}

void Iec104ClientDialog::onSendYc()
{
    const int ioa = selectedIoa();
    if (ioa <= 0 || !m_points.contains(ioa)) {
        QMessageBox::information(this, "发送遥测", "请先在点表中选择遥测点。");
        return;
    }
    const ClientPoint &pt = m_points.value(ioa);
    if (pt.type != PointType::YC) {
        QMessageBox::information(this, "发送遥测", "请选择遥测点。");
        return;
    }
    if (!m_client.isConnected()) {
        QMessageBox::warning(this, "发送遥测", "未连接，发送失败。");
        return;
    }
    m_client.sendYC(static_cast<quint32>(ioa), pt.ycValue);
    appendEvent(QString("发送遥测 IOA=%1 值=%2").arg(ioa).arg(pt.ycValue, 0, 'f', 3));
}

void Iec104ClientDialog::onRemovePoint()
{
    const int ioa = selectedIoa();
    if (ioa <= 0) {
        QMessageBox::information(this, "删除点", "请先在点表中选择一行。");
        return;
    }
    m_points.remove(ioa);
    refreshTable();
    updateConnectEnabled();
    appendEvent(QString("删除点 IOA=%1").arg(ioa));
}

void Iec104ClientDialog::onRowDoubleClicked(int row, int column)
{
    Q_UNUSED(column);
    if (row < 0 || row >= ui->table_points->rowCount())
        return;
    const int ioa = ui->table_points->item(row, 0)->text().toInt();
    if (!m_points.contains(ioa))
        return;

    ClientPoint &pt = m_points[ioa];
    if (pt.type == PointType::YX) {
        const bool oldOn = pt.yxOn;
        pt.yxOn = !oldOn;
        if (m_client.isConnected())
            m_client.sendYX(static_cast<quint32>(ioa), pt.yxOn);
        appendEvent(QString("遥信变位 IOA=%1 %2→%3%4")
                        .arg(ioa).arg(oldOn ? "合" : "分").arg(pt.yxOn ? "合" : "分")
                        .arg(m_client.isConnected() ? "" : "（未连接，仅本地切换）"));
    } else {
        bool ok = false;
        const double v = QInputDialog::getDouble(this, "修改遥测值",
            QString("IOA=%1 遥测值：").arg(ioa),
            pt.ycValue, -1000000.0, 1000000.0, 3, &ok);
        if (!ok)
            return;
        pt.ycValue = static_cast<float>(v);
        appendEvent(QString("遥测修改值 IOA=%1 → %2").arg(ioa).arg(pt.ycValue, 0, 'f', 3));
    }
    updateRow(ioa);
}

void Iec104ClientDialog::onClientStateChanged(Iec104Client::ConnState state)
{
    if (ui->lbl_status) {
        switch (state) {
        case Iec104Client::Connected:
            ui->lbl_status->setText("● 已连接");
            ui->lbl_status->setStyleSheet("color: green; font-weight: bold;");
            break;
        case Iec104Client::Connecting:
            ui->lbl_status->setText("● 连接中...");
            ui->lbl_status->setStyleSheet("color: orange; font-weight: bold;");
            break;
        default:
            ui->lbl_status->setText("● 已断开");
            ui->lbl_status->setStyleSheet("color: red; font-weight: bold;");
            break;
        }
    }
    const bool connected = (state == Iec104Client::Connected);
    const bool connecting = (state == Iec104Client::Connecting);
    updateConnectEnabled();
    ui->btn_disconnect->setEnabled(connected || connecting);
    ui->btn_gi->setEnabled(connected);
    ui->btn_timesync->setEnabled(connected);
    ui->btn_yk_test->setEnabled(connected);
    ui->btn_send_yx->setEnabled(connected);
    ui->btn_send_yc->setEnabled(connected);
    ui->le_ip->setEnabled(!connected && !connecting);
    ui->sp_port->setEnabled(!connected && !connecting);
    ui->sp_asdu->setEnabled(!connected && !connecting);
    if (!connected)
        updateStatus();
}

void Iec104ClientDialog::onClientEvent(const QString &event)
{
    appendEvent(event);
}

void Iec104ClientDialog::onCommandFinished(quint8 type, quint32 ioa, bool ok,
                                           const QString &desc, bool silent)
{
    Q_UNUSED(silent);
    appendEvent(QString("%1 IOA=%2：%3")
                    .arg(type == C_SE_NC_1 ? "遥调" : "遥控").arg(ioa)
                    .arg(ok ? desc : desc + "（失败）"));
    highlightRow(static_cast<int>(ioa));
}

void Iec104ClientDialog::onYXReceived(quint32 ioa, bool value, quint8 quality,
                                      const QDateTime &ts)
{
    Q_UNUSED(ts);
    const int key = static_cast<int>(ioa);
    if (m_points.contains(key)) {
        ClientPoint &pt = m_points[key];
        pt.yxOn = value;
        pt.quality = quality;
        updateRow(key);
    } else {
        // 接收未知点：自动加入点表（总召/自发上送的数据可直接展示）
        ClientPoint pt;
        pt.type = PointType::YX;
        pt.yxOn = value;
        pt.quality = quality;
        m_points.insert(key, pt);
        refreshTable();
        updateConnectEnabled();
    }
}

void Iec104ClientDialog::onYCReceived(quint32 ioa, float value, quint8 quality,
                                      const QDateTime &ts)
{
    Q_UNUSED(ts);
    const int key = static_cast<int>(ioa);
    if (m_points.contains(key)) {
        ClientPoint &pt = m_points[key];
        pt.ycValue = value;
        pt.quality = quality;
        updateRow(key);
    } else {
        ClientPoint pt;
        pt.type = PointType::YC;
        pt.ycValue = value;
        pt.quality = quality;
        m_points.insert(key, pt);
        refreshTable();
        updateConnectEnabled();
    }
}

void Iec104ClientDialog::onGIComplete()
{
    appendEvent("总召结束");
}

void Iec104ClientDialog::applyFilter()
{
    // 按“类型”下拉 + 搜索关键字（IOA/名称/类型/值）隐藏不匹配行
    const QString typeText = ui->cmb_filter->currentText();
    const QString search = ui->le_search->text().trimmed();
    const bool typeFilter = (typeText != QStringLiteral("全部"));
    for (int r = 0; r < ui->table_points->rowCount(); ++r) {
        bool visible = true;
        if (typeFilter) {
            const QString cellType = ui->table_points->item(r, 2)->text();
            visible = (cellType == typeText);
        }
        if (visible && !search.isEmpty()) {
            const QString ioaText = ui->table_points->item(r, 0)->text();
            const QString nameText = ui->table_points->item(r, 1)->text();
            const QString typeCell = ui->table_points->item(r, 2)->text();
            const QString valueCell = ui->table_points->item(r, 3)->text();
            visible = ioaText.contains(search, Qt::CaseInsensitive)
                   || nameText.contains(search, Qt::CaseInsensitive)
                   || typeCell.contains(search, Qt::CaseInsensitive)
                   || valueCell.contains(search, Qt::CaseInsensitive);
        }
        ui->table_points->setRowHidden(r, !visible);
    }
}

void Iec104ClientDialog::updateConnectEnabled()
{
    // 无点表时不允许连接（无数据可收发展示）
    const bool connected = (m_client.state() == Iec104Client::Connected);
    const bool connecting = (m_client.state() == Iec104Client::Connecting);
    ui->btn_connect->setEnabled(!connected && !connecting && !m_points.isEmpty());
}

void Iec104ClientDialog::updateStatus()
{
    const qint64 secs = m_client.onlineSeconds();
    if (ui->lbl_online) {
        ui->lbl_online->setText(
            QString("在线：%1:%2:%3")
                .arg(static_cast<int>(secs / 3600), 2, 10, QLatin1Char('0'))
                .arg(static_cast<int>((secs % 3600) / 60), 2, 10, QLatin1Char('0'))
                .arg(static_cast<int>(secs % 60), 2, 10, QLatin1Char('0')));
    }
    if (ui->lbl_txrx)
        ui->lbl_txrx->setText(QString("收发：%1 / %2")
                                  .arg(m_client.txCount()).arg(m_client.rxCount()));
}

void Iec104ClientDialog::appendEvent(const QString &event)
{
    if (!ui->lw_events)
        return;
    const QString ts = QDateTime::currentDateTime().toString("HH:mm:ss");
    ui->lw_events->addItem(QString("[%1] %2").arg(ts, event));
    if (ui->lw_events->count() > 1000) {
        ui->lw_events->blockSignals(true);
        while (ui->lw_events->count() > 900)
            delete ui->lw_events->takeItem(0);
        ui->lw_events->blockSignals(false);
    }
    ui->lw_events->scrollToBottom();
}

void Iec104ClientDialog::highlightRow(int ioa)
{
    for (int r = 0; r < ui->table_points->rowCount(); ++r) {
        QTableWidgetItem *ioaItem = ui->table_points->item(r, 0);
        if (!ioaItem || ioaItem->text().toInt() != ioa)
            continue;
        ui->table_points->selectRow(r);
        ui->table_points->scrollToItem(ioaItem);
        return;
    }
}

QString Iec104ClientDialog::valueText(const ClientPoint &pt) const
{
    if (pt.type == PointType::YX)
        return pt.yxOn ? QStringLiteral("合") : QStringLiteral("分");
    if (pt.type == PointType::YC)
        return QString::number(pt.ycValue, 'f', 3);
    return QStringLiteral("—");   // 遥控/遥调无值展示
}

void Iec104ClientDialog::refreshTable()
{
    ui->table_points->setRowCount(0);
    int r = 0;
    for (auto it = m_points.constBegin(); it != m_points.constEnd(); ++it) {
        const ClientPoint &pt = it.value();
        ui->table_points->insertRow(r);
        ui->table_points->setItem(r, 0, new QTableWidgetItem(QString::number(it.key())));
        ui->table_points->setItem(r, 1, new QTableWidgetItem(pt.name));
        ui->table_points->setItem(r, 2, new QTableWidgetItem(pointTypeName(pt.type)));
        ui->table_points->setItem(r, 3, new QTableWidgetItem(valueText(pt)));
        ui->table_points->setItem(r, 4, new QTableWidgetItem(
            pt.quality & 0x80 ? QStringLiteral("BAD") : QStringLiteral("GOOD")));
        ++r;
    }
    applyFilter();
}

void Iec104ClientDialog::updateRow(int ioa)
{
    if (!m_points.contains(ioa))
        return;
    const ClientPoint &pt = m_points.value(ioa);
    for (int r = 0; r < ui->table_points->rowCount(); ++r) {
        QTableWidgetItem *ioaItem = ui->table_points->item(r, 0);
        if (!ioaItem || ioaItem->text().toInt() != ioa)
            continue;
        if (QTableWidgetItem *valItem = ui->table_points->item(r, 3))
            valItem->setText(valueText(pt));
        if (QTableWidgetItem *qItem = ui->table_points->item(r, 4))
            qItem->setText(pt.quality & 0x80
                               ? QStringLiteral("BAD") : QStringLiteral("GOOD"));
        return;
    }
}

void Iec104ClientDialog::importPoints(const QMap<int, ClientPoint> &points,
                                      const QString &summary)
{
    m_points = points;
    refreshTable();
    updateConnectEnabled();
    appendEvent(summary);
    QMessageBox::information(this, "导入点表", summary);
}

int Iec104ClientDialog::selectedIoa() const
{
    const int row = ui->table_points->currentRow();
    if (row < 0 || row >= ui->table_points->rowCount())
        return -1;
    return ui->table_points->item(row, 0)->text().toInt();
}
