#include "iec104serverdialog.h"
#include "ui_iec104serverdialog.h"

#include "projectdata/pointtypes.h"
#include "store/pointdata/pointdatarecords.h"
#include "store/facade/dbmanager.h"
#include "simulation/core/simu104framepolicy.h"
#include "ui/widgets/communicationeventwidget.h"
#include "ui/widgets/framepreviewwidget.h"
#include "integration/powercomm/dataparsers.h"
static_assert(RCD_PARSER_ABI_VERSION == 4, "RcdParser ABI mismatch");

#include <QFileDialog>
#include <QFileInfo>
#include <QSettings>
#include <QDir>
#include <QApplication>
#include <QInputDialog>
#include <QMessageBox>
#include <QHeaderView>
#include "platform/network/common/networkinterfacequery.h"

Iec104ServerDialog::Iec104ServerDialog(QWidget *parent)
    : QDialog(parent)
    , ui(std::make_unique<Ui::Iec104ServerDialog>())
{
    ui->setupUi(this);
    ui->lw_frames->configure(simu104FrameFunctionFilters(),
                             QStringLiteral("IEC104报文"));

    // 允许最小化/最大化窗口
    setWindowFlag(Qt::WindowMinimizeButtonHint, true);
    setWindowFlag(Qt::WindowMaximizeButtonHint, true);

    ui->table_points->setColumnCount(5);
    ui->table_points->setHorizontalHeaderLabels(
        {QStringLiteral("类型"), QStringLiteral("IOA"), QStringLiteral("描述"),
         QStringLiteral("值"), QStringLiteral("品质")});
    ui->table_points->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    ui->table_points->setSelectionBehavior(QAbstractItemView::SelectRows);
    ui->table_points->setEditTriggers(QAbstractItemView::NoEditTriggers);
    ui->table_points->setAlternatingRowColors(true);
    // 枚举本机已配置 IPv4 的物理网卡（虚拟网卡已过滤），选中后回填监听IP
    const QStringList cards =
        NetworkInterfaceQuery::physicalInterfaceNames(true);
    for (const QString &card : cards) {
        const NetworkInterfaceInfo info = NetworkInterfaceQuery::find(card);
        if (!info.valid)
            continue;
        const QString ip = info.ip;
        ui->cmb_nic->addItem(card, ip);
    }
    // 选中网卡后自动设置监听的本机IP
    connect(ui->cmb_nic, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int index) {
                if (index >= 0)
                    ui->le_ip->setText(ui->cmb_nic->itemData(index).toString());
            });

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
    connect(ui->table_points, &QTableWidget::cellDoubleClicked,
            this, &Iec104ServerDialog::onRowDoubleClicked);
    // 筛选/搜索联动点表显示
    connect(ui->cmb_filter, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int) { applyFilter(); });
    connect(ui->le_search, &QLineEdit::textChanged,
            this, [this](const QString &) { applyFilter(); });

    connect(&m_server, &Iec104Server::stateChanged,
            this, &Iec104ServerDialog::onServerStateChanged);
    connect(&m_server, &Iec104Server::eventOccurred,
            this, &Iec104ServerDialog::onServerEvent);
    connect(&m_server, &Iec104Server::frameSent, this,
            [this](const QByteArray &raw) { appendFrame(raw, true); });
    connect(&m_server, &Iec104Server::frameReceived, this,
            [this](const QByteArray &raw) { appendFrame(raw, false); });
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
    QString parseError;
    if (ext == "rcd") {
        RcdParser parser;
        const auto parseStatus = parser.parse(path);
        ok = parseStatus.isSuccess();
        if (!ok)
            parseError = parseStatus.error().message;   // 与 Excel 分支一致：失败时展示具体解析原因
        if (ok) {
            // 遥信初始值=分，遥测初始值=0；点号按工程 104 约定归一化（遥测段 0x4000）
            QMap<int, PointRow> pts;
            const QVector<YXInfo> yxList = parser.yxList();
            const QVector<YCInfo> ycList = parser.ycList();
            for (const YXInfo &p : yxList) {
                PointRow r;
                r.type = PointType::YX;
                r.yxOn = false;
                r.desc = p.des.isEmpty() ? p.alias : p.des;
                const int ioa = normalize104Ioa(PointType::YX, p.yxNo);
                if (ioa > 0)
                    pts.insert(ioa, r);
            }
            for (const YCInfo &p : ycList) {
                PointRow r;
                r.type = PointType::YC;
                r.ycValue = 0.0f;
                r.desc = p.des.isEmpty() ? p.alias : p.des;
                const int ioa = normalize104Ioa(PointType::YC, p.ycNo);
                if (ioa > 0)
                    pts.insert(ioa, r);
            }
            // 汇总实际写入点表的点数，保证提示数量与表格行数一致
            int yxCnt = 0, ycCnt = 0, ykCnt = 0;
            countPointTypes(pts, yxCnt, ycCnt, ykCnt);
            summary = QString("已从RCD导入 %1 个遥信、%2 个遥测")
                          .arg(yxCnt).arg(ycCnt);
            importPoints(pts, summary);
        }
    } else if (ext == "xlsx") {
        const auto parseResult = XlsxParser::parse(path);
        ok = parseResult.isSuccess();
        if (!ok)
            parseError = parseResult.error().message;
        if (ok) {
            const XlsxPointTable &pointTable = parseResult.value();
            const auto &yxList = pointTable.yxPoints;
            const auto &ycList = pointTable.ycPoints;
            const auto &ykList = pointTable.ykPoints;
            // 遥信初始值=分，遥测初始值=0；IOA 按工程约定归一化（与主站模拟一致）
            QMap<int, PointRow> pts;
            for (const XlsxPoint &p : yxList) {
                PointRow r;
                r.type = PointType::YX;
                r.yxOn = false;
                r.desc = p.signalName.isEmpty() ? p.bayName : p.signalName;
                const int ioa = normalize104Ioa(PointType::YX, p.id);
                if (ioa > 0)
                    pts.insert(ioa, r);
            }
            for (const XlsxPoint &p : ycList) {
                PointRow r;
                r.type = PointType::YC;
                r.ycValue = 0.0f;
                r.desc = p.signalName.isEmpty() ? p.bayName : p.signalName;
                const int ioa = normalize104Ioa(PointType::YC, p.id);
                if (ioa > 0)
                    pts.insert(ioa, r);
            }
            // 遥控点一并导入（按位置反馈遥信参与总召/变位联动）：
            // IOA 取表头 104 通道起始位置 + 序号 - 1（与主站模拟一致）
            for (const XlsxPoint &p : ykList) {
                PointRow r;
                r.type = PointType::YK;
                r.yxOn = false;
                r.desc = p.signalName.isEmpty() ? p.bayName : p.signalName;
                const int ioa = p.startIoa > 0 ? p.startIoa + p.id - 1 : p.id;
                if (ioa > 0)
                    pts.insert(ioa, r);
            }
            // 汇总实际写入点表的点数，保证提示数量与表格行数一致
            int yxCnt = 0, ycCnt = 0, ykCnt = 0;
            countPointTypes(pts, yxCnt, ycCnt, ykCnt);
            summary = QString("已从Excel导入 %1 个遥信、%2 个遥测、%3 个遥控反馈")
                          .arg(yxCnt).arg(ycCnt).arg(ykCnt);
            importPoints(pts, summary);
        }
    }
    QApplication::restoreOverrideCursor();

    if (!ok)
        QMessageBox::warning(this, "导入点表",
            parseError.isEmpty() ? "点表解析失败，请检查文件格式。"
                                 : QString("点表解析失败：%1").arg(parseError));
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
    for (const MasterPointRecord &mp : masterPts) {
        PointRow r;
        r.yxOn = false;
        r.ycValue = 0.0f;
        r.desc = mp.description.isEmpty() ? mp.name : mp.description;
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
    }

    // 汇总实际写入点表的点数，保证提示数量与表格行数一致
    int yxCnt = 0, ycCnt = 0, ykCnt = 0;
    countPointTypes(pts, yxCnt, ycCnt, ykCnt);
    importPoints(pts, QString("已从当前工程导入 %1 个遥信、%2 个遥测、%3 个遥控反馈")
                      .arg(yxCnt).arg(ycCnt).arg(ykCnt));
}

void Iec104ServerDialog::onRowDoubleClicked(int row, int column)
{
    Q_UNUSED(column);
    if (row < 0 || row >= ui->table_points->rowCount())
        return;
    // 空指针防护：与 applyFilter/highlightRow 一致，避免单元格缺失时崩溃
    const QTableWidgetItem *ioaItem = ui->table_points->item(row, 1);   // 列1=IOA
    if (!ioaItem)
        return;
    const int ioa = ioaItem->text().toInt();
    if (!m_points.contains(ioa))
        return;

    PointRow &pt = m_points[ioa];
    if (pt.type == PointType::YX || pt.type == PointType::YK) {
        // 遥信/遥控反馈变位：双击切换 合/分 并立即自发上送
        const bool oldOn = pt.yxOn;
        pt.yxOn = !oldOn;
        applyPointToServer(ioa, pt, true);
        ui->lw_events->appendEvent(
            QString("%1变位 IOA=%2 %3→%4（自发上送）")
                .arg(pt.type == PointType::YX ? QStringLiteral("遥信")
                                              : QStringLiteral("遥控反馈"))
                .arg(ioa).arg(oldOn ? "合" : "分").arg(pt.yxOn ? "合" : "分"));
    } else if (pt.type == PointType::YC) {
        // 遥测修改值：弹窗输入新值
        bool ok = false;
        const double v = QInputDialog::getDouble(this, "修改遥测值",
            QString("IOA=%1 遥测值：").arg(ioa),
            pt.ycValue, -1000000.0, 1000000.0, 3, &ok);
        if (!ok)
            return;
        // 值以 IEEE754 单精度存储并按 M_ME_NC_1 短浮点上送（104 规约即单精度）：
        // 大数值的第 3 位小数可能被舍入，界面回显即为线上真实值。
        pt.ycValue = static_cast<float>(v);
        applyPointToServer(ioa, pt, false);
        ui->lw_events->appendEvent(
            QString("遥测修改值 IOA=%1 → %2").arg(ioa).arg(pt.ycValue, 0, 'f', 3));
    } else {
        // 未定义反馈语义的类型不允许通过双击误改为遥测值。
        ui->lw_events->appendEvent(
            QString("点类型 %1 不支持手动修改（IOA=%2）")
                .arg(pointTypeName(pt.type)).arg(ioa));
        return;
    }
    refreshTable();
}

void Iec104ServerDialog::applyFilter()
{
    // 按“类型”下拉 + 搜索关键字（IOA/类型/描述/值）隐藏不匹配行
    const QString typeText = ui->cmb_filter->currentText();
    const QString search = ui->le_search->text().trimmed();
    const bool typeFilter = (typeText != QStringLiteral("全部"));
    for (int r = 0; r < ui->table_points->rowCount(); ++r) {
        // 空指针防护：单元格缺失时视为不匹配（与 highlightRow/onPointUpdated 一致）
        const QTableWidgetItem *typeItem = ui->table_points->item(r, 0);   // 列0=类型
        bool visible = !typeFilter || (typeItem && typeItem->text() == typeText);
        if (visible && !search.isEmpty()) {
            const QTableWidgetItem *ioaItem = ui->table_points->item(r, 1);   // 列1=IOA
            const QTableWidgetItem *descItem = ui->table_points->item(r, 2);  // 列2=描述
            const QTableWidgetItem *valueItem = ui->table_points->item(r, 3); // 列3=值
            visible = (ioaItem && ioaItem->text().contains(search, Qt::CaseInsensitive))
                   || (typeItem && typeItem->text().contains(search, Qt::CaseInsensitive))
                   || (descItem && descItem->text().contains(search, Qt::CaseInsensitive))
                   || (valueItem && valueItem->text().contains(search, Qt::CaseInsensitive));
        }
        ui->table_points->setRowHidden(r, !visible);
    }
}

void Iec104ServerDialog::onServerStateChanged(bool running)
{
    if (!running) {
        // lib60870 停止从站时不会逐条回调连接关闭，界面需主动清空旧连接。
        m_giInProgress = false;
        m_connectedIpCounts.clear();
        updateClientLabel();
    }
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
    ui->lw_events->appendEvent(event);
}

void Iec104ServerDialog::onCommandReceived(quint8 type, quint32 ioa, const QString &desc)
{
    Q_UNUSED(type);
    ui->lw_events->appendEvent(QString("收到命令：%1").arg(desc));
    highlightRow(static_cast<int>(ioa));
}

void Iec104ServerDialog::appendFrame(const QByteArray &raw, bool sent)
{
    // 总召请求帧本身先展示，随后的应答数据保持在同一分类窗口内。
    const bool startsGi = !sent && simu104StartsGeneralInterrogation(raw);
    const bool giActive = m_giInProgress || startsGi;
    ui->lw_frames->enqueueFrame(raw, sent, 0, {},
                                simu104FrameFunction(raw, giActive));
    if (startsGi)
        m_giInProgress = true;
    if (sent && simu104FinishesGeneralInterrogation(raw))
        m_giInProgress = false;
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
    if (m_points.contains(ioa))
        row.desc = m_points.value(ioa).desc;   // 保留已有描述
    m_points.insert(ioa, row);

    const QString value = (row.type == PointType::YX || row.type == PointType::YK
                           || row.type == PointType::YT)
        ? (row.yxOn ? QStringLiteral("合") : QStringLiteral("分"))
        : QString::number(row.ycValue, 'f', 3);
    for (int r = 0; r < ui->table_points->rowCount(); ++r) {
        QTableWidgetItem *ioaItem = ui->table_points->item(r, 1);   // 列1=IOA
        if (!ioaItem || ioaItem->text().toInt() != ioa)
            continue;
        // 空指针防护：表格行可能因筛选/重建处于中间状态
        if (QTableWidgetItem *typeItem = ui->table_points->item(r, 0))
            typeItem->setText(pointTypeName(type));
        if (QTableWidgetItem *valItem = ui->table_points->item(r, 3))
            valItem->setText(value);
        if (QTableWidgetItem *qItem = ui->table_points->item(r, 4))
            qItem->setText(quality & 0x80 ? QStringLiteral("BAD") : QStringLiteral("GOOD"));
        return;
    }
    // 点表里还没有该 IOA：整表刷新（新点也会进入总召应答）
    refreshTable();
}

void Iec104ServerDialog::onClientConnected(const QString &ip)
{
    ++m_connectedIpCounts[ip];
    updateClientLabel();
}

void Iec104ServerDialog::onClientDisconnected(const QString &ip)
{
    auto it = m_connectedIpCounts.find(ip);
    if (it != m_connectedIpCounts.end()) {
        if (--it.value() <= 0)
            m_connectedIpCounts.erase(it);
    }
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
    int count = 0;
    QStringList clients;
    for (auto it = m_connectedIpCounts.constBegin(); it != m_connectedIpCounts.constEnd(); ++it) {
        count += it.value();
        clients.append(it.value() > 1
            ? QStringLiteral("%1×%2").arg(it.key()).arg(it.value())
            : it.key());
    }
    if (count == 0) {
        ui->lbl_client->setText(QStringLiteral("客户端：0"));
    } else {
        ui->lbl_client->setText(QString("客户端：%1（%2）")
                                    .arg(count).arg(clients.join(QStringLiteral(", "))));
    }
}

void Iec104ServerDialog::highlightRow(int ioa)
{
    for (int r = 0; r < ui->table_points->rowCount(); ++r) {
        QTableWidgetItem *ioaItem = ui->table_points->item(r, 1);   // 列1=IOA
        if (!ioaItem || ioaItem->text().toInt() != ioa)
            continue;
        // 行被筛选条件隐藏时先恢复显示，确保命令定位可见（下次筛选会按条件重新隐藏）
        ui->table_points->setRowHidden(r, false);
        ui->table_points->selectRow(r);
        ui->table_points->scrollToItem(ioaItem);
        return;
    }
}

void Iec104ServerDialog::countPointTypes(const QMap<int, PointRow> &points,
                                         int &yxCnt, int &ycCnt, int &ykCnt)
{
    // 以最终点表为准清点：重复点号已覆盖、非法点号已过滤、遥调反馈已归入遥控
    yxCnt = ycCnt = ykCnt = 0;
    for (auto it = points.constBegin(); it != points.constEnd(); ++it) {
        switch (it.value().type) {
        case PointType::YX: ++yxCnt; break;
        case PointType::YC: ++ycCnt; break;
        case PointType::YK: ++ykCnt; break;
        default: break;
        }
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
        ui->table_points->setItem(r, 0, new QTableWidgetItem(pointTypeName(row.type)));
        ui->table_points->setItem(r, 1, new QTableWidgetItem(QString::number(ioa)));
        ui->table_points->setItem(r, 2, new QTableWidgetItem(row.desc));
        const QString value = (row.type == PointType::YX || row.type == PointType::YK
                               || row.type == PointType::YT)
            ? (row.yxOn ? QStringLiteral("合") : QStringLiteral("分"))
            : QString::number(row.ycValue, 'f', 3);
        ui->table_points->setItem(r, 3, new QTableWidgetItem(value));
        ui->table_points->setItem(r, 4,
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
    ui->lw_events->appendEvent(summary);
    QMessageBox::information(this, "导入点表", summary);
}
