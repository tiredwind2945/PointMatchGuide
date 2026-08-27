#include "iec61850serverdialog.h"
#include "ui_iec61850serverdialog.h"

#include "dbtypes.h"
#include "include/dataparsers.h"
#include "iec61850simuhelper.h"
#include "ui/simuuihelper.h"

#include <QFileDialog>
#include <QFileInfo>
#include <QSettings>
#include <QDir>
#include <QFile>
#include <QInputDialog>
#include <QItemSelectionModel>
#include <QMessageBox>
#include <QHeaderView>
#include <QDateTime>
#include <QRandomGenerator>
#include <QTreeWidget>
#include <QIntValidator>
#include <QDoubleValidator>

Iec61850ServerDialog::Iec61850ServerDialog(QWidget *parent)
    : QDialog(parent)
    , ui(std::make_unique<Ui::Iec61850ServerDialog>())
{
    ui->setupUi(this);

    // QDialog 在部分桌面环境默认不提供最大化按钮，独立工具窗口需要显式开启。
    setWindowFlag(Qt::WindowMaximizeButtonHint, true);
    setSizeGripEnabled(true);

    ui->table_points->setColumnCount(5);
    ui->table_points->setHorizontalHeaderLabels(
        {QStringLiteral("引用"), QStringLiteral("描述"), QStringLiteral("类型"),
         QStringLiteral("值"), QStringLiteral("品质")});
    ui->table_points->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    ui->table_points->setSelectionBehavior(QAbstractItemView::SelectRows);
    ui->table_points->setEditTriggers(QAbstractItemView::NoEditTriggers);
    ui->table_points->setAlternatingRowColors(true);
    // 表头右键菜单：隐藏/显示列（与主窗口 61850 点表一致）
    setupTableHeaderContextMenu(ui->table_points);
    setupEventListContextMenu(ui->lw_events);
    setupEventListContextMenu(ui->lw_frames);

    // 拆分器拉伸比与初始大小（对齐主窗口 61850 装置模拟页：IED 树窄栏）
    ui->sp_main->setStretchFactor(0, 1);
    ui->sp_main->setStretchFactor(1, 4);
    ui->sp_main->setSizes({220, 1060});
    ui->sp_bottom->setStretchFactor(0, 1);
    ui->sp_bottom->setStretchFactor(1, 2);
    ui->sp_bottom->setSizes({430, 850});
    ui->tree_ied->setColumnWidth(1, 70);

    // 类型过滤下拉（静态项：全部 + 遥信/遥测/遥控/遥调）
    ui->cmb_type->addItems({QStringLiteral("全部"), QStringLiteral("遥信"),
                            QStringLiteral("遥测"), QStringLiteral("遥控"),
                            QStringLiteral("遥调")});

    // 自动模拟参数输入校验（与主窗口 61850 页一致）
    ui->le_period->setValidator(new QIntValidator(1, 60000, this));
    QDoubleValidator *dblValidator = new QDoubleValidator(-1e9, 1e9, 4, this);
    ui->le_step->setValidator(dblValidator);
    ui->le_min->setValidator(dblValidator);
    ui->le_max->setValidator(dblValidator);

    m_statusTimer.setInterval(1000);
    connect(&m_statusTimer, &QTimer::timeout, this, &Iec61850ServerDialog::updateStatus);
    m_statusTimer.start();

    m_autoTimer.setInterval(1000);
    connect(&m_autoTimer, &QTimer::timeout, this, &Iec61850ServerDialog::onAutoTick);

    connect(ui->btn_choose_scd, &QPushButton::clicked, this, &Iec61850ServerDialog::onChooseScd);
    connect(ui->btn_start, &QPushButton::clicked, this, &Iec61850ServerDialog::onStart);
    connect(ui->btn_stop, &QPushButton::clicked, this, &Iec61850ServerDialog::onStop);
    connect(ui->btn_reload, &QPushButton::clicked, this, &Iec61850ServerDialog::onReload);
    connect(ui->table_points, &QTableWidget::cellDoubleClicked,
            this, &Iec61850ServerDialog::onRowDoubleClicked);

    // 过滤栏与 IED 树
    connect(ui->btn_query, &QPushButton::clicked, this, &Iec61850ServerDialog::onFilterChanged);
    connect(ui->btn_refresh, &QPushButton::clicked, this, &Iec61850ServerDialog::onRefresh);
    connect(ui->cmb_ied, QOverload<const QString &>::of(&QComboBox::currentTextChanged),
            this, &Iec61850ServerDialog::onFilterChanged);
    connect(ui->cmb_type, QOverload<const QString &>::of(&QComboBox::currentTextChanged),
            this, &Iec61850ServerDialog::onFilterChanged);
    connect(ui->cmb_fc, QOverload<const QString &>::of(&QComboBox::currentTextChanged),
            this, &Iec61850ServerDialog::onFilterChanged);
    connect(ui->le_search, &QLineEdit::textChanged,
            this, [this](const QString &) { onFilterChanged(); });
    connect(ui->le_ied_search, &QLineEdit::textChanged,
            this, &Iec61850ServerDialog::onIedSearchChanged);
    connect(ui->tree_ied, &QTreeWidget::itemClicked,
            this, &Iec61850ServerDialog::onIedItemClicked);

    // 批量操作与自动模拟
    connect(ui->btn_reset_yx, &QPushButton::clicked, this, &Iec61850ServerDialog::onResetAllYx);
    connect(ui->btn_reset_all, &QPushButton::clicked, this, &Iec61850ServerDialog::onResetAllValues);
    connect(ui->btn_send_all, &QPushButton::clicked, this, &Iec61850ServerDialog::onSendAll);
    connect(ui->btn_auto_start, &QPushButton::clicked, this, &Iec61850ServerDialog::onAutoStart);
    connect(ui->btn_auto_stop, &QPushButton::clicked, this, &Iec61850ServerDialog::onAutoStop);

    connect(&m_server, &Ported61850Server::stateChanged,
            this, &Iec61850ServerDialog::onServerStateChanged);
    connect(&m_server, &Ported61850Server::eventOccurred,
            this, &Iec61850ServerDialog::onServerEvent);
    connect(&m_server, &Ported61850Server::frameSent, this,
            [this](const QByteArray &raw) { appendFrameToList(ui->lw_frames, raw, true); },
            Qt::QueuedConnection);
    connect(&m_server, &Ported61850Server::frameReceived, this,
            [this](const QByteArray &raw) { appendFrameToList(ui->lw_frames, raw, false); },
            Qt::QueuedConnection);
    connect(&m_server, &Ported61850Server::errorOccurred,
            this, &Iec61850ServerDialog::onServerError);
    connect(&m_server, &Ported61850Server::writeRequested,
            this, &Iec61850ServerDialog::onMmsWriteRequested,
            Qt::QueuedConnection);
    // 客户端关联跟踪：同一 IP 可能建立多个 association，必须累计
    connect(&m_server, &Ported61850Server::clientConnected, this,
            [this](const QString &ip, const QString &ied) {
        m_clientIeds.insert(ip, ied);
        m_clientCounts[ip] = m_clientCounts.value(ip, 0) + 1;
        updateIedTreeStatus();
        updateActionButtons();
        updateStatus();
    });
    connect(&m_server, &Ported61850Server::clientDisconnected, this,
            [this](const QString &ip, const QString &) {
        const int left = m_clientCounts.value(ip, 0) - 1;
        if (left > 0)
            m_clientCounts[ip] = left;
        else {
            m_clientCounts.remove(ip);
            m_clientIeds.remove(ip);
        }
        // 最后一个接收方断开时自动模拟上送无人接收，停止（对齐主窗口行为）
        if (m_server.clientCount() <= 0 && m_autoTimer.isActive()) {
            stopAutoSim();
            appendEvent("接收方已断开，自动模拟已停止");
        }
        updateIedTreeStatus();
        updateActionButtons();
        updateStatus();
    });

    onServerStateChanged(Ported61850Server::Stopped);
    refreshTable();
}

Iec61850ServerDialog::~Iec61850ServerDialog() = default;

void Iec61850ServerDialog::onChooseScd()
{
    const QString lastDir = QSettings().value("LastOpenDir", QDir::homePath()).toString();
    const QString path = QFileDialog::getOpenFileName(this, "选择SCD文件",
                                                      lastDir, "SCD文件(*.scd *.xml)");
    if (path.isEmpty())
        return;

    // 选择后先做轻量解析并立即刷新 IED 树，避免必须启动服务后才能看到导入结果。
    ScdParser parser;
    if (!parser.parse(path)) {
        QMessageBox::warning(this, "选择SCD", "SCD 文件解析失败，请检查文件格式。");
        return;
    }

    QStringList iedNames;
    const auto &ieds = parser.getIED();
    iedNames.reserve(ieds.size());
    for (const IEDInfo &ied : ieds) {
        if (!ied.name.trimmed().isEmpty() && !iedNames.contains(ied.name))
            iedNames.append(ied.name);
    }

    QSettings().setValue("LastOpenDir", QFileInfo(path).absolutePath());
    ui->lbl_scd_path->setText(path);
    // 新文件尚未加载进 P6，清除旧点表，IED 树显示新文件的解析预览。
    stopAutoSim();
    m_points.clear();
    for (const IEDInfo &ied : ieds) {
        for (const Point &point : ied.points) {
            const int type = pointTypeFromFc(point.fc);
            if (type < PointType::YX || type > PointType::YT
                    || point.reference.trimmed().isEmpty())
                continue;

            PointRow row;
            row.ref = point.reference;
            row.desc = point.desc;
            row.ied = ied.name;
            row.fc = point.fc;
            row.type = type;
            // 服务启动前没有 P6 运行值，预览值使用与主界面模型一致的默认零值。
            m_points.insert(row.ref, row);
        }
    }
    refreshTable();
    populateIedPreview(iedNames);
    applyFilter();
    appendEvent(QString("SCD 已导入：%1（IED %2 个）").arg(path).arg(iedNames.size()));
}

void Iec61850ServerDialog::onStart()
{
    const QString scd = ui->lbl_scd_path->text().trimmed();
    if (scd.isEmpty() || scd == "—" || !QFile::exists(scd)) {
        QMessageBox::warning(this, "61850服务端", "请先选择有效的 SCD 文件。");
        return;
    }
    const QString ip = ui->le_ip->text().trimmed();
    m_server.setScdFile(scd);
    const PowerComm::Status status = m_server.startServer(
        ip.isEmpty() ? QStringLiteral("0.0.0.0") : ip, ui->sp_port->value());
    if (!status) {
        QMessageBox::warning(this, "61850服务端",
                             status.error().message.isEmpty()
                                 ? QStringLiteral("启动参数校验失败")
                                 : status.error().message);
        return;
    }
    appendEvent(QString("正在启动 61850 服务端（%1:%2）...")
                    .arg(ip.isEmpty() ? "0.0.0.0" : ip).arg(ui->sp_port->value()));
}

void Iec61850ServerDialog::onStop()
{
    m_reloadPending = false;    // 手动停止取消待重启
    m_server.stopServer();
}

void Iec61850ServerDialog::onReload()
{
    const QString scd = ui->lbl_scd_path->text().trimmed();
    if (scd.isEmpty() || scd == "—" || !QFile::exists(scd)) {
        QMessageBox::information(this, "重新加载SCD", "请先选择有效的 SCD 文件。");
        return;
    }
    // P6/MMS 数据模型不支持安全热加载，重新加载通过重启服务完成
    if (m_server.state() != Ported61850Server::Stopped) {
        if (QMessageBox::question(this, "重新加载SCD",
                "重新加载需要重启 61850 服务，是否继续？",
                QMessageBox::Yes | QMessageBox::No) != QMessageBox::Yes)
            return;
        m_reloadPending = true;     // Stopped 状态回调中自动重启
        m_server.stopServer();
        return;
    }
    onStart();
}

void Iec61850ServerDialog::onServerStateChanged(Ported61850Server::ServerState state)
{
    if (ui->lbl_status) {
        switch (state) {
        case Ported61850Server::Running:
            ui->lbl_status->setText("● 运行中");
            ui->lbl_status->setStyleSheet("color: green; font-weight: bold;");
            m_startTime = QDateTime::currentDateTime();
            // SCD 模型加载完成，构建点表
            buildPointTable();
            break;
        case Ported61850Server::Starting:
            ui->lbl_status->setText("● 启动中...");
            ui->lbl_status->setStyleSheet("color: orange; font-weight: bold;");
            break;
        default:
            ui->lbl_status->setText("● 已停止");
            ui->lbl_status->setStyleSheet("color: red; font-weight: bold;");
            m_startTime = QDateTime();
            break;
        }
    }
    // 服务停止后客户端连接全部失效：清空映射、停自动模拟
    if (state == Ported61850Server::Stopped) {
        stopAutoSim();
        m_clientIeds.clear();
        m_clientCounts.clear();
        // 重新加载流程：停止完成后自动重启
        if (m_reloadPending) {
            m_reloadPending = false;
            onStart();
        }
    }
    updateIedTreeStatus();
    const bool running = (state == Ported61850Server::Running);
    const bool starting = (state == Ported61850Server::Starting);
    ui->btn_start->setEnabled(!running && !starting);
    ui->btn_stop->setEnabled(running || starting);
    ui->btn_reload->setEnabled(!starting);
    ui->btn_choose_scd->setEnabled(!running && !starting);
    ui->le_ip->setEnabled(!running && !starting);
    ui->sp_port->setEnabled(!running && !starting);
    updateActionButtons();
    updateStatus();
}

void Iec61850ServerDialog::onServerEvent(const QString &event)
{
    appendEvent(event);
}

void Iec61850ServerDialog::onServerError(const PowerComm::Error &error)
{
    appendEvent("错误：" + error.message);
    QMessageBox::warning(this, "61850服务端", error.message);
}

void Iec61850ServerDialog::onMmsWriteRequested(const QString &reference,
                                                const QVariant &value)
{
    auto it = m_points.find(reference);
    if (it == m_points.end()) {
        // 控制回调通常给出叶子引用，点表按 DO/结构引用建行；选择其最长
        // DO 前缀，避免同一 LN 下多个数据对象互相误匹配。
        auto best = m_points.end();
        for (auto candidate = m_points.begin(); candidate != m_points.end(); ++candidate) {
            const QString prefix = candidate.key() + QLatin1Char('$');
            if (reference.startsWith(prefix)
                    && (best == m_points.end()
                        || candidate.key().size() > best.key().size()))
                best = candidate;
        }
        it = best;
    }
    if (it == m_points.end()) {
        appendEvent(QString("MMS Write 未匹配点表：%1").arg(reference));
        return;
    }

    if (it->type == PointType::YX || it->type == PointType::YK)
        it->yxOn = value.toBool();
    else if (it->type == PointType::YC || it->type == PointType::YT)
        it->ycValue = value.toDouble();
    updatePointRow(it.key());
    appendEvent(QString("MMS Write %1 = %2").arg(it.key(), value.toString()));
}

void Iec61850ServerDialog::onRowDoubleClicked(int row, int column)
{
    Q_UNUSED(column);
    if (row < 0 || row >= ui->table_points->rowCount())
        return;
    const QString ref = ui->table_points->item(row, 0)->text();
    if (!m_points.contains(ref))
        return;

    PointRow &pt = m_points[ref];
    pt.quality = ui->chk_bad->isChecked() ? 0x20 : 0;   // 内部约定 bit5=BAD

    if (pt.type == PointType::YX) {
        const bool oldOn = pt.yxOn;
        pt.yxOn = !oldOn;
        m_server.updateData(QString(), ref, pt.yxOn, pt.quality);
        appendEvent(QString("遥信变位 %1 %2→%3（已触发报告）")
                        .arg(ref).arg(oldOn ? "合" : "分").arg(pt.yxOn ? "合" : "分"));
    } else if (pt.type == PointType::YC) {
        bool ok = false;
        const double v = QInputDialog::getDouble(this, "修改遥测值",
            QString("%1\n遥测值：").arg(ref), pt.ycValue,
            -1000000.0, 1000000.0, 3, &ok);
        if (!ok)
            return;
        pt.ycValue = v;
        m_server.updateData(QString(), ref, pt.ycValue, pt.quality);
        appendEvent(QString("遥测修改值 %1 → %2（已触发报告）")
                        .arg(ref).arg(pt.ycValue, 0, 'f', 3));
    } else {
        appendEvent(QString("控制点 %1 由主站操作，模拟端只读。").arg(ref));
        return;
    }
    updatePointRow(ref);
}

void Iec61850ServerDialog::updateStatus()
{
    if (ui->lbl_client)
        ui->lbl_client->setText(QString("客户端：%1").arg(m_server.clientCount()));
    if (ui->lbl_report)
        ui->lbl_report->setText(QString("报告：%1").arg(m_server.reportCount()));
    if (ui->lbl_online) {
        const qint64 secs = m_startTime.isValid()
            ? m_startTime.secsTo(QDateTime::currentDateTime()) : 0;
        ui->lbl_online->setText(
            QString("在线：%1:%2:%3")
                .arg(static_cast<int>(secs / 3600), 2, 10, QLatin1Char('0'))
                .arg(static_cast<int>((secs % 3600) / 60), 2, 10, QLatin1Char('0'))
                .arg(static_cast<int>(secs % 60), 2, 10, QLatin1Char('0')));
    }
}

// ---------------------------------------------------------------------------
// 过滤与 IED 树
// ---------------------------------------------------------------------------

void Iec61850ServerDialog::onFilterChanged()
{
    applyFilter();
}

void Iec61850ServerDialog::onRefresh()
{
    // 从 P6 模型重读各点当前值（手动改值已实时写入 P6，重读与界面一致），
    // 再重建 IED 树并应用筛选（对齐主窗口"刷新"语义）
    for (auto it = m_points.begin(); it != m_points.end(); ++it) {
        QVariant value;
        if (!m_server.readData(it.key(), &value))
            continue;
        if (it->type == PointType::YX || it->type == PointType::YK)
            it->yxOn = value.toBool();
        else if (it->type == PointType::YC || it->type == PointType::YT)
            it->ycValue = value.toDouble();
    }
    refreshTable();
    populateIedTree();
    applyFilter();
    appendEvent("点表已刷新（重读 P6 模型当前值）");
}

void Iec61850ServerDialog::onIedSearchChanged(const QString &text)
{
    // 仅过滤 IED 树显示项，不影响点表
    for (int i = 0; i < ui->tree_ied->topLevelItemCount(); ++i) {
        QTreeWidgetItem *item = ui->tree_ied->topLevelItem(i);
        item->setHidden(!text.isEmpty()
                        && !item->text(0).contains(text, Qt::CaseInsensitive));
    }
}

void Iec61850ServerDialog::onIedItemClicked(QTreeWidgetItem *item, int column)
{
    Q_UNUSED(column);
    if (!item)
        return;
    const QString iedName = item->text(0);
    if (iedName.isEmpty())
        return;
    // 与主界面一致：树点击直接过滤点表，同时反向同步 IED 下拉。
    const int idx = ui->cmb_ied->findText(iedName);
    if (idx >= 0) {
        const bool selectionChanged = ui->cmb_ied->currentIndex() != idx;
        ui->cmb_ied->setCurrentIndex(idx);
        // 重复点击当前 IED 时下拉不发信号，仍需显式保证视图应用过滤。
        if (!selectionChanged)
            applyFilter();
    }
}

void Iec61850ServerDialog::applyFilter()
{
    const QString filterIed = ui->cmb_ied->currentText();
    const int filterType = pointTypeFromName(ui->cmb_type->currentText());
    const QString filterFc = ui->cmb_fc->currentText();
    const QString keyword = ui->le_search->text();

    for (int r = 0; r < ui->table_points->rowCount(); ++r) {
        QTableWidgetItem *refItem = ui->table_points->item(r, 0);
        if (!refItem)
            continue;
        const auto it = m_points.constFind(refItem->text());
        if (it == m_points.constEnd())
            continue;
        const PointRow &pt = it.value();
        ui->table_points->setRowHidden(r,
            !Iec61850Simu::pointMatchesFilter(filterIed, filterType, filterFc,
                                              keyword, pt.ied, pt.type,
                                              pt.fc, pt.ref, pt.desc));
    }

    // 与主界面一致：IED 下拉变化时同步树选中，“全部”清空树选择。
    if (filterIed.isEmpty() || filterIed == QStringLiteral("全部")) {
        ui->tree_ied->clearSelection();
    } else {
        for (int i = 0; i < ui->tree_ied->topLevelItemCount(); ++i) {
            QTreeWidgetItem *item = ui->tree_ied->topLevelItem(i);
            if (item && item->text(0) == filterIed) {
                ui->tree_ied->setCurrentItem(item, 0,
                    QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
                ui->tree_ied->scrollToItem(item);
                break;
            }
        }
    }
}

void Iec61850ServerDialog::populateIedTree()
{
    ui->tree_ied->clear();

    // 收集去重 IED 与 FC
    QStringList ieds;
    QStringList fcs;
    for (auto it = m_points.constBegin(); it != m_points.constEnd(); ++it) {
        if (!it->ied.isEmpty() && !ieds.contains(it->ied))
            ieds.append(it->ied);
        if (!it->fc.isEmpty() && !fcs.contains(it->fc))
            fcs.append(it->fc);
    }

    for (const QString &ied : ieds) {
        auto *item = new QTreeWidgetItem({ied, QString()});
        item->setFlags(item->flags() & ~Qt::ItemIsEditable);
        ui->tree_ied->addTopLevelItem(item);
    }
    ui->tree_ied->resizeColumnToContents(0);

    // 更新 IED / FC 过滤下拉（首项"全部"，尽量保留原选中）
    reloadComboItems(ui->cmb_ied, ieds);
    reloadComboItems(ui->cmb_fc, fcs);

    ui->lbl_ied->setText(QString("IED：%1").arg(ieds.size()));
    updateIedTreeStatus();
}

void Iec61850ServerDialog::populateIedPreview(const QStringList &iedNames)
{
    ui->tree_ied->clear();
    for (const QString &ied : iedNames) {
        auto *item = new QTreeWidgetItem({ied, QStringLiteral("待启动")});
        item->setFlags(item->flags() & ~Qt::ItemIsEditable);
        item->setForeground(1, QBrush(Qt::gray));
        ui->tree_ied->addTopLevelItem(item);
    }
    ui->tree_ied->resizeColumnToContents(0);

    QStringList fcs;
    for (auto it = m_points.constBegin(); it != m_points.constEnd(); ++it) {
        if (!it->fc.isEmpty() && !fcs.contains(it->fc))
            fcs.append(it->fc);
    }

    // 与主界面一致，IED 和 FC 筛选项均随当前 SCD 点表刷新。
    reloadComboItems(ui->cmb_ied, iedNames);
    reloadComboItems(ui->cmb_fc, fcs);
    ui->lbl_ied->setText(QString("IED：%1").arg(iedNames.size()));
    onIedSearchChanged(ui->le_ied_search->text());
}

void Iec61850ServerDialog::updateIedTreeStatus()
{
    // 服务停止 → 全部"停止"；运行中按客户端连接区分"通信中/未连接"
    const bool srvRunning = (m_server.state() == Ported61850Server::Running);
    QMap<QString, int> iedClientCount;
    for (auto it = m_clientIeds.cbegin(); it != m_clientIeds.cend(); ++it) {
        if (!it.value().isEmpty())
            iedClientCount[it.value()] += m_clientCounts.value(it.key(), 0);
    }

    for (int i = 0; i < ui->tree_ied->topLevelItemCount(); ++i) {
        QTreeWidgetItem *item = ui->tree_ied->topLevelItem(i);
        const QString ied = item->text(0);
        const int clients = iedClientCount.value(ied, 0);
        if (!srvRunning) {
            item->setText(1, QStringLiteral("停止"));
            item->setForeground(1, QBrush(Qt::gray));
        } else if (clients > 0) {
            item->setText(1, QStringLiteral("通信中(%1)").arg(clients));
            item->setForeground(1, QBrush(Qt::darkGreen));
        } else {
            item->setText(1, QStringLiteral("未连接"));
            item->setForeground(1, QBrush(QColor(200, 110, 0)));
        }
    }
}

void Iec61850ServerDialog::updateActionButtons()
{
    // 无接收方（服务未运行或无客户端）时批量与自动模拟上送无人接收，禁用
    const bool hasReceiver = (m_server.state() == Ported61850Server::Running)
                             && m_server.clientCount() > 0;
    ui->btn_reset_yx->setEnabled(hasReceiver);
    ui->btn_reset_all->setEnabled(hasReceiver);
    ui->btn_send_all->setEnabled(hasReceiver);
    ui->btn_auto_start->setEnabled(hasReceiver);
    // 停止按钮仅在自动模拟运行中可用（onAutoStart/onAutoStop 再调整）
    if (!hasReceiver)
        ui->btn_auto_stop->setEnabled(false);
}

// ---------------------------------------------------------------------------
// 批量操作
// ---------------------------------------------------------------------------

void Iec61850ServerDialog::onResetAllYx()
{
    if (m_server.state() != Ported61850Server::Running) {
        QMessageBox::information(this, "全部遥信复位", "请先启动61850服务！");
        return;
    }
    int changed = 0;
    for (auto it = m_points.begin(); it != m_points.end(); ++it) {
        PointRow &pt = it.value();
        if (pt.type != PointType::YX || !pt.yxOn)
            continue;
        pt.yxOn = false;
        pt.quality = 0;
        m_server.updateData(QString(), pt.ref, false, 0);
        ++changed;
    }
    refreshTable();
    applyFilter();
    appendEvent(QString("全部遥信复位（%1 点变位）").arg(changed));
}

void Iec61850ServerDialog::onResetAllValues()
{
    if (m_server.state() != Ported61850Server::Running) {
        QMessageBox::information(this, "全部恢复默认", "请先启动61850服务！");
        return;
    }
    int changed = 0;
    for (auto it = m_points.begin(); it != m_points.end(); ++it) {
        PointRow &pt = it.value();
        // 默认值约定与主窗口 61850 页一致：遥信→分，遥测→0
        const QVariant defVal = (pt.type == PointType::YX)
            ? QVariant(false) : QVariant(0.0);
        const QVariant curVal = (pt.type == PointType::YX)
            ? QVariant(pt.yxOn) : QVariant(pt.ycValue);
        if (pt.type != PointType::YX && pt.type != PointType::YC)
            continue;
        pt.quality = 0;
        if (curVal == defVal)
            continue;
        if (pt.type == PointType::YX)
            pt.yxOn = false;
        else
            pt.ycValue = 0.0;
        m_server.updateData(QString(), pt.ref, defVal, 0);
        ++changed;
    }
    refreshTable();
    applyFilter();
    appendEvent(QString("全部恢复默认值（%1 点变化）").arg(changed));
}

void Iec61850ServerDialog::onSendAll()
{
    if (m_server.state() != Ported61850Server::Running) {
        QMessageBox::information(this, "全部发送", "请先启动61850服务！");
        return;
    }
    if (m_server.clientCount() <= 0) {
        QMessageBox::information(this, "全部发送", "暂无客户端连接，发送无接收方！");
        return;
    }
    // 仅遥信/遥测可上送（遥控/遥调由主站操作）
    int operable = 0;
    for (auto it = m_points.constBegin(); it != m_points.constEnd(); ++it) {
        if (it->type == PointType::YX || it->type == PointType::YC)
            ++operable;
    }
    if (operable == 0) {
        QMessageBox::information(this, "全部发送", "没有可发送的点。");
        return;
    }
    if (QMessageBox::question(this, "全部发送",
            QString("确定发送 %1 个点的当前值吗？").arg(operable),
            QMessageBox::Yes | QMessageBox::No) != QMessageBox::Yes)
        return;
    int sent = 0;
    for (auto it = m_points.constBegin(); it != m_points.constEnd(); ++it) {
        const PointRow &pt = it.value();
        if (pt.type != PointType::YX && pt.type != PointType::YC)
            continue;
        m_server.updateData(QString(), pt.ref,
                               pt.type == PointType::YX ? QVariant(pt.yxOn)
                                                        : QVariant(pt.ycValue),
                               pt.quality);
        ++sent;
    }
    appendEvent(QString("全部发送（%1 点）").arg(sent));
}

// ---------------------------------------------------------------------------
// 自动模拟
// ---------------------------------------------------------------------------

void Iec61850ServerDialog::onAutoStart()
{
    if (m_server.state() != Ported61850Server::Running) {
        QMessageBox::information(this, "自动模拟", "请先启动61850服务！");
        return;
    }
    if (m_server.clientCount() <= 0) {
        QMessageBox::information(this, "自动模拟",
            "暂无客户端连接，自动模拟无接收方！");
        return;
    }
    const bool autoMode = ui->rdo_periodic->isChecked()
                          || ui->rdo_random->isChecked()
                          || ui->rdo_sine->isChecked();
    if (!autoMode) {
        QMessageBox::information(this, "自动模拟", "请先选择自动模拟模式（周期/随机/正弦）！");
        return;
    }

    // 目标点：点表当前选中行，必须为遥测
    const int row = ui->table_points->currentRow();
    if (row < 0) {
        QMessageBox::information(this, "自动模拟", "请先在表格中选择一个遥测点！");
        return;
    }
    const QString ref = ui->table_points->item(row, 0)->text();
    if (!m_points.contains(ref))
        return;
    if (m_points[ref].type != PointType::YC) {
        QMessageBox::information(this, "自动模拟", "请选择遥测点！");
        return;
    }

    // 校验参数，防止空字符串或非法值（与主窗口 61850 页一致）
    m_autoStep = !ui->le_step->text().isEmpty() ? ui->le_step->text().toDouble() : 1.0;
    m_autoMin  = !ui->le_min->text().isEmpty()  ? ui->le_min->text().toDouble()  : 0.0;
    m_autoMax  = !ui->le_max->text().isEmpty()  ? ui->le_max->text().toDouble()  : 300.0;
    if (m_autoMin >= m_autoMax)
        m_autoMax = m_autoMin + 1.0;
    if (qFuzzyIsNull(m_autoStep))
        m_autoStep = 1.0;

    int period = !ui->le_period->text().isEmpty() ? ui->le_period->text().toInt() : 1000;
    if (period <= 0)
        period = 1000;

    m_autoRef = ref;
    m_autoTick = 0;
    m_autoTimer.setInterval(period);
    m_autoTimer.start();

    ui->btn_auto_stop->setEnabled(true);
    appendEvent(QString("开始自动模拟: %1").arg(ref));
}

void Iec61850ServerDialog::onAutoStop()
{
    if (m_autoRef.isEmpty() && !m_autoTimer.isActive())
        return;
    stopAutoSim();
    appendEvent("停止自动模拟");
}

void Iec61850ServerDialog::onAutoTick()
{
    auto it = m_points.find(m_autoRef);
    if (it == m_points.end()) {
        stopAutoSim();
        return;
    }
    PointRow &pt = it.value();

    // 模式映射（手动模式不会进入：onAutoStart 已拦截）
    Iec61850Simu::AutoMode mode = Iec61850Simu::AutoMode::Periodic;
    if (ui->rdo_random->isChecked())
        mode = Iec61850Simu::AutoMode::Random;
    else if (ui->rdo_sine->isChecked())
        mode = Iec61850Simu::AutoMode::Sine;

    const double rand01 = QRandomGenerator::global()->generateDouble();
    const double next = Iec61850Simu::nextAutoValue(mode, pt.ycValue, m_autoStep,
                                                    m_autoMin, m_autoMax,
                                                    m_autoTick, rand01);
    if (mode == Iec61850Simu::AutoMode::Sine)
        ++m_autoTick;

    pt.ycValue = next;
    m_server.updateData(QString(), pt.ref, next, pt.quality);
    updatePointRow(pt.ref);
}

void Iec61850ServerDialog::stopAutoSim()
{
    if (m_autoTimer.isActive())
        m_autoTimer.stop();
    m_autoRef.clear();
    m_autoTick = 0;
    if (ui->btn_auto_stop)
        ui->btn_auto_stop->setEnabled(false);
}

// ---------------------------------------------------------------------------
// 点表构建与刷新
// ---------------------------------------------------------------------------

void Iec61850ServerDialog::appendEvent(const QString &event)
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

void Iec61850ServerDialog::buildPointTable()
{
    stopAutoSim();      // 点表重建后行号/引用失效，自动模拟不得继续
    m_points.clear();
    const QMap<QString, QString> descs = m_server.dataObjectDescriptions();
    int added = 0;
    for (auto it = descs.constBegin(); it != descs.constEnd(); ++it) {
        const QString ref = it.key();
        // 引用格式 <LD>/<LN>$<FC>$<DO>：FC 段推导点类型
        const QString fc = ref.section('$', 1);
        const int type = pointTypeFromFc(fc);
        if (type < PointType::YX || type > PointType::YT)
            continue;
        QVariant value;
        QString iedName;
        if (!m_server.readData(ref, &value, &iedName))
            continue;
        PointRow r;
        r.ref = ref;
        r.desc = it.value();
        r.fc = fc;
        r.type = type;
        r.ied = iedName;
        // 初始值取 P6 模型实际值（SCD 加载后的初值），保证显示与服务端一致
        if (type == PointType::YX || type == PointType::YK)
            r.yxOn = value.toBool();
        else if (type == PointType::YC || type == PointType::YT)
            r.ycValue = value.toDouble();
        m_points.insert(ref, r);
        ++added;
    }
    refreshTable();
    populateIedTree();
    applyFilter();
    appendEvent(QString("SCD 点表加载完成：%1 点（ST/MX/CO/SP）").arg(added));
}

void Iec61850ServerDialog::refreshTable()
{
    ui->table_points->setRowCount(0);
    m_rowByRef.clear();
    int r = 0;
    for (auto it = m_points.constBegin(); it != m_points.constEnd(); ++it) {
        const PointRow &pt = it.value();
        ui->table_points->insertRow(r);
        ui->table_points->setItem(r, 0, new QTableWidgetItem(pt.ref));
        ui->table_points->setItem(r, 1, new QTableWidgetItem(pt.desc));
        ui->table_points->setItem(r, 2, new QTableWidgetItem(pointTypeName(pt.type)));
        ui->table_points->setItem(r, 3, new QTableWidgetItem(valueText(pt)));
        ui->table_points->setItem(r, 4, new QTableWidgetItem(
            pt.quality & 0x20 ? QStringLiteral("BAD") : QStringLiteral("GOOD")));
        m_rowByRef.insert(pt.ref, r);
        ++r;
    }
}

void Iec61850ServerDialog::updatePointRow(const QString &ref)
{
    const auto rowIt = m_rowByRef.constFind(ref);
    const auto ptIt = m_points.constFind(ref);
    if (rowIt == m_rowByRef.constEnd() || ptIt == m_points.constEnd())
        return;
    const int r = rowIt.value();
    const PointRow &pt = ptIt.value();
    if (auto *item = ui->table_points->item(r, 3))
        item->setText(valueText(pt));
    if (auto *item = ui->table_points->item(r, 4))
        item->setText(pt.quality & 0x20 ? QStringLiteral("BAD") : QStringLiteral("GOOD"));
}

QString Iec61850ServerDialog::valueText(const PointRow &pt) const
{
    return pt.type == PointType::YX || pt.type == PointType::YK
        ? (pt.yxOn ? QStringLiteral("合") : QStringLiteral("分"))
        : QString::number(pt.ycValue, 'f', 3);
}
