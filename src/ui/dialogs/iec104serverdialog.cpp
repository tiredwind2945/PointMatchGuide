#include "iec104serverdialog.h"
#include "ui_iec104serverdialog.h"

#include "dbtypes.h"
#include "dbmanager.h"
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

Iec104ServerDialog::Iec104ServerDialog(QWidget *parent)
    : QDialog(parent)
    , ui(std::make_unique<Ui::Iec104ServerDialog>())
{
    ui->setupUi(this);

    // 允许最小化/最大化窗口
    setWindowFlag(Qt::WindowMinimizeButtonHint, true);
    setWindowFlag(Qt::WindowMaximizeButtonHint, true);

    ui->table_points->setColumnCount(4);
    ui->table_points->setHorizontalHeaderLabels(
        {QStringLiteral("IOA"), QStringLiteral("类型"),
         QStringLiteral("值"), QStringLiteral("品质")});
    ui->table_points->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    ui->table_points->setSelectionBehavior(QAbstractItemView::SelectRows);
    ui->table_points->setEditTriggers(QAbstractItemView::NoEditTriggers);
    ui->table_points->setAlternatingRowColors(true);

    ui->rdo_yx_on->setChecked(true);
    ui->sp_yc->setEnabled(false);   // 默认遥信

    // 状态栏 1s 刷新（在线时间 / 收发计数）
    m_statusTimer.setInterval(1000);
    connect(&m_statusTimer, &QTimer::timeout, this, &Iec104ServerDialog::updateStatus);
    m_statusTimer.start();

    connect(ui->btn_start, &QPushButton::clicked, this, &Iec104ServerDialog::onStartClicked);
    connect(ui->btn_stop, &QPushButton::clicked, this, &Iec104ServerDialog::onStopClicked);
    connect(ui->btn_import, &QPushButton::clicked,
            this, &Iec104ServerDialog::onImport);
    connect(ui->btn_import_project, &QPushButton::clicked,
            this, &Iec104ServerDialog::onImportProject);
    connect(ui->btn_close, &QPushButton::clicked, this, &QDialog::accept);
    connect(ui->btn_add, &QPushButton::clicked, this, &Iec104ServerDialog::onAddPoint);
    connect(ui->btn_send_selected, &QPushButton::clicked,
            this, &Iec104ServerDialog::onSendSelected);
    connect(ui->btn_remove, &QPushButton::clicked, this, &Iec104ServerDialog::onRemovePoint);
    connect(ui->table_points, &QTableWidget::cellDoubleClicked,
            this, &Iec104ServerDialog::onRowDoubleClicked);
    connect(ui->cmb_type, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &Iec104ServerDialog::onTypeChanged);
    // 筛选/搜索联动点表显示
    connect(ui->cmb_filter, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int) { applyFilter(); });
    connect(ui->le_search, &QLineEdit::textChanged,
            this, [this](const QString &) { applyFilter(); });

    connect(&m_server, &Iec104Server::stateChanged,
            this, &Iec104ServerDialog::onServerStateChanged);
    connect(&m_server, &Iec104Server::eventOccurred,
            this, &Iec104ServerDialog::onServerEvent);
    connect(&m_server, &Iec104Server::commandReceived,
            this, &Iec104ServerDialog::onCommandReceived);
    connect(&m_server, &Iec104Server::pointUpdated,
            this, &Iec104ServerDialog::onPointUpdated);
    connect(&m_server, &Iec104Server::clientConnected,
            this, &Iec104ServerDialog::onClientConnected);
    connect(&m_server, &Iec104Server::clientDisconnected,
            this, &Iec104ServerDialog::onClientDisconnected);

    onServerStateChanged(false);
    refreshTable();
    updateStartEnabled();
}

Iec104ServerDialog::~Iec104ServerDialog() = default;

void Iec104ServerDialog::onStartClicked()
{
    const QString ip = ui->le_ip->text().trimmed();
    m_server.start(ip, ui->sp_port->value(),
                   static_cast<quint16>(ui->sp_asdu->value()));
}

void Iec104ServerDialog::onStopClicked()
{
    m_server.stop();
}

void Iec104ServerDialog::onImport()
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
            // 遥信初始值=分，遥测初始值=0；点号按工程 104 约定归一化（遥测段 0x4000）
            QMap<int, PointRow> pts;
            const QVector<YXInfo> yxList = parser.yxList();
            const QVector<YCInfo> ycList = parser.ycList();
            for (const YXInfo &p : yxList) {
                PointRow r;
                r.type = PointType::YX;
                r.yxOn = false;
                const int ioa = normalize104Ioa(PointType::YX, p.yxNo);
                if (ioa > 0)
                    pts.insert(ioa, r);
            }
            for (const YCInfo &p : ycList) {
                PointRow r;
                r.type = PointType::YC;
                r.ycValue = 0.0f;
                const int ioa = normalize104Ioa(PointType::YC, p.ycNo);
                if (ioa > 0)
                    pts.insert(ioa, r);
            }
            summary = QString("已从RCD导入 %1 个遥信、%2 个遥测")
                          .arg(yxList.size()).arg(ycList.size());
            importPoints(pts, summary);
        }
    } else if (ext == "xlsx") {
        QList<XlsxPointEx> yxList, ycList, ykList;
        ok = XlsxParser::parseAll(path, &yxList, &ycList, &ykList);
        if (ok) {
            // 遥信初始值=分，遥测初始值=0；IOA 按工程约定归一化（与主站模拟一致）
            QMap<int, PointRow> pts;
            int ykCnt = 0;
            for (const XlsxPointEx &p : yxList) {
                PointRow r;
                r.type = PointType::YX;
                r.yxOn = false;
                const int ioa = normalize104Ioa(PointType::YX, p.id);
                if (ioa > 0)
                    pts.insert(ioa, r);
            }
            for (const XlsxPointEx &p : ycList) {
                PointRow r;
                r.type = PointType::YC;
                r.ycValue = 0.0f;
                const int ioa = normalize104Ioa(PointType::YC, p.id);
                if (ioa > 0)
                    pts.insert(ioa, r);
            }
            // 遥控点一并导入（按位置反馈遥信参与总召/变位联动）：
            // IOA 取表头 104 通道起始位置 + 序号 - 1（与主站模拟一致）
            for (const XlsxPointEx &p : ykList) {
                PointRow r;
                r.type = PointType::YK;
                r.yxOn = false;
                const int ioa = p.startIoa > 0 ? p.startIoa + p.id - 1 : p.id;
                if (ioa > 0) {
                    pts.insert(ioa, r);
                    ++ykCnt;
                }
            }
            summary = QString("已从Excel导入 %1 个遥信、%2 个遥测、%3 个遥控反馈")
                          .arg(yxList.size()).arg(ycList.size()).arg(ykCnt);
            importPoints(pts, summary);
        }
    }
    QApplication::restoreOverrideCursor();

    if (!ok)
        QMessageBox::warning(this, "导入点表", "点表解析失败，请检查文件格式。");
    QSettings().setValue("LastOpenDir", QFileInfo(path).absolutePath());
}

void Iec104ServerDialog::onImportProject()
{
    if (!DBManager::instance().isProjectOpen()) {
        QMessageBox::warning(this, "导入点表",
                             "当前未打开工程，请先打开工程，或改用“导入Excel点表”。");
        return;
    }

    const int projectId = DBManager::instance().currentProjectId();
    const auto masterPts = DBManager::instance().loadMasterPoints(projectId);
    QMap<int, PointRow> pts;
    int yxCnt = 0, ycCnt = 0, ykCnt = 0;
    for (const MasterPointRecord &mp : masterPts) {
        PointRow r;
        r.yxOn = false;
        r.ycValue = 0.0f;
        int ioa = 0;
        if (mp.pointType == PointType::YX || mp.pointType == PointType::YC) {
            r.type = mp.pointType;
            ioa = normalize104Ioa(mp.pointType, mp.ioa);
        } else if (mp.pointType == PointType::YK || mp.pointType == PointType::YT) {
            // 遥控/遥调点作为“位置反馈遥信”参与联动；仅收录已带 104 段地址的点
            // （重导入后 master_point.ioa 已含遥控段起始位置，如 0x6005），
            // 旧工程仍为段内序号时跳过，避免与遥信段同号互相覆盖
            ioa = normalize104Ioa(mp.pointType, mp.ioa);
            if (ioa < 0x6000)
                continue;
            r.type = PointType::YK;
        } else {
            continue;
        }
        if (ioa <= 0)
            continue;
        pts.insert(ioa, r);
        if (mp.pointType == PointType::YX) ++yxCnt;
        else if (mp.pointType == PointType::YC) ++ycCnt;
        else ++ykCnt;
    }

    importPoints(pts, QString("已从当前工程导入 %1 个遥信、%2 个遥测、%3 个遥控反馈")
                      .arg(yxCnt).arg(ycCnt).arg(ykCnt));
}

void Iec104ServerDialog::onAddPoint()
{
    const int ioa = ui->sp_ioa->value();
    if (ioa <= 0) {
        QMessageBox::warning(this, "104服务端", "请输入有效的 IOA（1-16777215）");
        return;
    }

    PointRow row;
    row.type = ui->cmb_type->currentIndex() == 0 ? PointType::YX : PointType::YC;
    row.yxOn = ui->rdo_yx_on->isChecked();
    row.ycValue = static_cast<float>(ui->sp_yc->value());
    row.quality = ui->chk_bad->isChecked() ? 0x80 : 0;   // 104 QDS：IV=bit7=0x80 表示 BAD
    m_points.insert(ioa, row);
    // 仅更新点表（总召应答值），不自发上送；需要上送时用“发送选中”
    applyPointToServer(ioa, row, false);

    refreshTable();
    updateStartEnabled();
    appendEvent(QString("添加/更新点 IOA=%1（%2）")
                    .arg(ioa).arg(pointTypeName(row.type)));
}

void Iec104ServerDialog::onRowDoubleClicked(int row, int column)
{
    Q_UNUSED(column);
    if (row < 0 || row >= ui->table_points->rowCount())
        return;
    const int ioa = ui->table_points->item(row, 0)->text().toInt();
    if (!m_points.contains(ioa))
        return;

    PointRow &pt = m_points[ioa];
    if (pt.type == PointType::YX) {
        // 遥信变位：双击切换 合/分 并立即自发上送（与"发送选中"行为一致）
        const bool oldOn = pt.yxOn;
        pt.yxOn = !oldOn;
        applyPointToServer(ioa, pt, true);
        appendEvent(QString("遥信变位 IOA=%1 %2→%3（自发上送）")
                        .arg(ioa).arg(oldOn ? "合" : "分").arg(pt.yxOn ? "合" : "分"));
    } else {
        // 遥测修改值：弹窗输入新值
        bool ok = false;
        const double v = QInputDialog::getDouble(this, "修改遥测值",
            QString("IOA=%1 遥测值：").arg(ioa),
            pt.ycValue, -1000000.0, 1000000.0, 3, &ok);
        if (!ok)
            return;
        pt.ycValue = static_cast<float>(v);
        applyPointToServer(ioa, pt, false);
        appendEvent(QString("遥测修改值 IOA=%1 → %2").arg(ioa).arg(pt.ycValue, 0, 'f', 3));
    }
    refreshTable();
}

void Iec104ServerDialog::onSendSelected()
{
    const int row = ui->table_points->currentRow();
    if (row < 0 || row >= ui->table_points->rowCount()) {
        QMessageBox::information(this, "发送", "请先在点表中选择一行。");
        return;
    }
    const int ioa = ui->table_points->item(row, 0)->text().toInt();
    if (!m_points.contains(ioa))
        return;

    const PointRow &pt = m_points.value(ioa);
    applyPointToServer(ioa, pt, true);   // 按当前值自发上送
    if (pt.type == PointType::YX) {
        appendEvent(QString("发送遥信 IOA=%1 值=%2（变位上送）")
                        .arg(ioa).arg(pt.yxOn ? "合" : "分"));
    } else {
        appendEvent(QString("发送遥测 IOA=%1 值=%2")
                        .arg(ioa).arg(pt.ycValue, 0, 'f', 3));
    }
}

void Iec104ServerDialog::onRemovePoint()
{
    const int row = ui->table_points->currentRow();
    if (row < 0)
        return;
    const int ioa = ui->table_points->item(row, 0)->text().toInt();
    m_points.remove(ioa);
    m_server.removePoint(ioa);
    refreshTable();
    updateStartEnabled();
    appendEvent(QString("删除点 IOA=%1").arg(ioa));
}

void Iec104ServerDialog::onTypeChanged(int index)
{
    const bool isYc = (index == 1);
    ui->sp_yc->setEnabled(isYc);
    ui->rdo_yx_on->setEnabled(!isYc);
    ui->rdo_yx_off->setEnabled(!isYc);
}

void Iec104ServerDialog::applyFilter()
{
    // 按“类型”下拉 + 搜索关键字（IOA/类型/值）隐藏不匹配行
    const QString typeText = ui->cmb_filter->currentText();
    const QString search = ui->le_search->text().trimmed();
    const bool typeFilter = (typeText != QStringLiteral("全部"));
    for (int r = 0; r < ui->table_points->rowCount(); ++r) {
        bool visible = true;
        if (typeFilter) {
            const QString cellType = ui->table_points->item(r, 1)->text();
            visible = (cellType == typeText);
        }
        if (visible && !search.isEmpty()) {
            const QString ioaText = ui->table_points->item(r, 0)->text();
            const QString typeCell = ui->table_points->item(r, 1)->text();
            const QString valueCell = ui->table_points->item(r, 2)->text();
            visible = ioaText.contains(search, Qt::CaseInsensitive)
                   || typeCell.contains(search, Qt::CaseInsensitive)
                   || valueCell.contains(search, Qt::CaseInsensitive);
        }
        ui->table_points->setRowHidden(r, !visible);
    }
}

void Iec104ServerDialog::onServerStateChanged(bool running)
{
    if (ui->lbl_status) {
        ui->lbl_status->setText(running ? "● 运行中" : "● 已停止");
        ui->lbl_status->setStyleSheet(running
            ? "color: green; font-weight: bold;"
            : "color: red; font-weight: bold;");
    }
    updateStartEnabled();
    ui->btn_stop->setEnabled(running);
    ui->le_ip->setEnabled(!running);
    ui->sp_port->setEnabled(!running);
    ui->sp_asdu->setEnabled(!running);
    if (!running)
        updateStatus();
}

void Iec104ServerDialog::onServerEvent(const QString &event)
{
    appendEvent(event);
}

void Iec104ServerDialog::onCommandReceived(quint8 type, quint32 ioa, const QString &desc)
{
    Q_UNUSED(type);
    appendEvent(QString("收到命令：%1").arg(desc));
    highlightRow(static_cast<int>(ioa));
}

// 点值变化（收到主站上送 / 遥控/遥调执行联动）：同步本地点表并刷新表格行
void Iec104ServerDialog::onPointUpdated(int ioa, int type, bool yxOn, float ycValue,
                                        quint8 quality)
{
    PointRow row;
    row.type = type;
    row.yxOn = yxOn;
    row.ycValue = ycValue;
    row.quality = quality;
    m_points.insert(ioa, row);

    const QString value = (row.type == PointType::YX || row.type == PointType::YK
                           || row.type == PointType::YT)
        ? (row.yxOn ? QStringLiteral("合") : QStringLiteral("分"))
        : QString::number(row.ycValue, 'f', 3);
    for (int r = 0; r < ui->table_points->rowCount(); ++r) {
        QTableWidgetItem *ioaItem = ui->table_points->item(r, 0);
        if (!ioaItem || ioaItem->text().toInt() != ioa)
            continue;
        // 空指针防护：表格行可能因筛选/重建处于中间状态
        if (QTableWidgetItem *typeItem = ui->table_points->item(r, 1))
            typeItem->setText(pointTypeName(type));
        if (QTableWidgetItem *valItem = ui->table_points->item(r, 2))
            valItem->setText(value);
        if (QTableWidgetItem *qItem = ui->table_points->item(r, 3))
            qItem->setText(quality & 0x80 ? QStringLiteral("BAD") : QStringLiteral("GOOD"));
        return;
    }
    // 点表里还没有该 IOA：整表刷新（新点也会进入总召应答）
    refreshTable();
}

void Iec104ServerDialog::onClientConnected(const QString &ip)
{
    m_connectedIps.insert(ip);
    updateClientLabel();
}

void Iec104ServerDialog::onClientDisconnected(const QString &ip)
{
    m_connectedIps.remove(ip);
    updateClientLabel();
}

void Iec104ServerDialog::updateStatus()
{
    const qint64 secs = m_server.onlineSeconds();
    if (ui->lbl_online) {
        ui->lbl_online->setText(
            QString("在线：%1:%2:%3")
                .arg(static_cast<int>(secs / 3600), 2, 10, QLatin1Char('0'))
                .arg(static_cast<int>((secs % 3600) / 60), 2, 10, QLatin1Char('0'))
                .arg(static_cast<int>(secs % 60), 2, 10, QLatin1Char('0')));
    }
    if (ui->lbl_txrx)
        ui->lbl_txrx->setText(QString("收发：%1 / %2")
                                  .arg(m_server.txCount()).arg(m_server.rxCount()));
    updateClientLabel();
}

void Iec104ServerDialog::updateClientLabel()
{
    if (!ui->lbl_client)
        return;
    const int count = m_connectedIps.size();
    if (count == 0) {
        ui->lbl_client->setText(QStringLiteral("客户端：0"));
    } else {
        const QStringList ips = m_connectedIps.values();
        ui->lbl_client->setText(QString("客户端：%1（%2）")
                                    .arg(count).arg(ips.join(QStringLiteral(", "))));
    }
}

void Iec104ServerDialog::appendEvent(const QString &event)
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

void Iec104ServerDialog::highlightRow(int ioa)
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

void Iec104ServerDialog::refreshTable()
{
    ui->table_points->setRowCount(0);
    int r = 0;
    for (auto it = m_points.constBegin(); it != m_points.constEnd(); ++it) {
        const int ioa = it.key();
        const PointRow &row = it.value();
        ui->table_points->insertRow(r);
        ui->table_points->setItem(r, 0, new QTableWidgetItem(QString::number(ioa)));
        ui->table_points->setItem(r, 1, new QTableWidgetItem(pointTypeName(row.type)));
        const QString value = (row.type == PointType::YX || row.type == PointType::YK
                               || row.type == PointType::YT)
            ? (row.yxOn ? QStringLiteral("合") : QStringLiteral("分"))
            : QString::number(row.ycValue, 'f', 3);
        ui->table_points->setItem(r, 2, new QTableWidgetItem(value));
        ui->table_points->setItem(r, 3,
            new QTableWidgetItem(row.quality & 0x80 ? QStringLiteral("BAD")
                                                    : QStringLiteral("GOOD")));
        ++r;
    }
    applyFilter();
}

void Iec104ServerDialog::updateStartEnabled()
{
    // 无点表时不允许启动（总召/自发上送无数据源）
    ui->btn_start->setEnabled(!m_server.isRunning() && !m_points.isEmpty());
}

void Iec104ServerDialog::applyPointToServer(int ioa, const PointRow &row, bool spontaneous)
{
    m_server.setPointValue(ioa, row.type, row.yxOn, row.ycValue, row.quality, spontaneous);
}

void Iec104ServerDialog::importPoints(const QMap<int, PointRow> &newPoints,
                                      const QString &summary)
{
    // 先删除旧点表中已不存在的点，再写入新点（不触发自发上送）
    const QList<int> oldIoas = m_points.keys();
    for (int ioa : oldIoas) {
        if (!newPoints.contains(ioa))
            m_server.removePoint(ioa);
    }
    m_points = newPoints;
    for (auto it = m_points.constBegin(); it != m_points.constEnd(); ++it) {
        m_server.setPointValue(it.key(), it.value().type, it.value().yxOn,
                               it.value().ycValue, it.value().quality, false);
    }
    refreshTable();
    updateStartEnabled();
    appendEvent(summary);
    QMessageBox::information(this, "导入点表", summary);
}
