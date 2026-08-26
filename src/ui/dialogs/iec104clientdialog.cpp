#include "iec104clientdialog.h"
#include "ui_iec104clientdialog.h"

#include "dbtypes.h"
#include "include/dataparsers.h"
static_assert(RCD_PARSER_ABI_VERSION == 2, "RcdParser ABI mismatch");

#include <QFileDialog>
#include <QFileInfo>
#include <QSettings>
#include <QDir>
#include <QApplication>
#include <QClipboard>
#include <QInputDialog>
#include <QMessageBox>
#include <QHeaderView>
#include <QDateTime>
#include <QListWidgetItem>
#include <QMenu>

Iec104ClientDialog::Iec104ClientDialog(QWidget *parent)
    : QDialog(parent)
    , ui(std::make_unique<Ui::Iec104ClientDialog>())
{
    ui->setupUi(this);

    // 允许最小化/最大化窗口
    setWindowFlag(Qt::WindowMinimizeButtonHint, true);
    setWindowFlag(Qt::WindowMaximizeButtonHint, true);
    ui->sp_bottom->setSizes({3000, 2000}); 

    ui->table_points->setColumnCount(6);
    ui->table_points->setHorizontalHeaderLabels(
        {QStringLiteral("IOA"), QStringLiteral("名称"), QStringLiteral("类型"),
         QStringLiteral("值"), QStringLiteral("品质"), QStringLiteral("数据更新时间")});
    // Interactive 允许用户拖动表头调整列宽，最后一列自动填满剩余空间。
    ui->table_points->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    ui->table_points->horizontalHeader()->setStretchLastSection(true);
    ui->table_points->setColumnWidth(0, 90);
    ui->table_points->setColumnWidth(1, 260);
    ui->table_points->setColumnWidth(2, 90);
    ui->table_points->setColumnWidth(3, 110);
    ui->table_points->setColumnWidth(4, 90);
    ui->table_points->setSelectionBehavior(QAbstractItemView::SelectRows);
    ui->table_points->setEditTriggers(QAbstractItemView::NoEditTriggers);
    ui->table_points->setAlternatingRowColors(true);

    // 通信事件和原始报文使用相同的多行复制交互。
    auto installLogCopyMenu = [this](QListWidget *list) {
        list->setSelectionMode(QAbstractItemView::ExtendedSelection);
        list->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(list, &QListWidget::customContextMenuRequested, this,
                [list](const QPoint &pos) {
            if (QListWidgetItem *clicked = list->itemAt(pos)) {
                if (!clicked->isSelected()) {
                    list->clearSelection();
                    clicked->setSelected(true);
                }
            }
            const QList<QListWidgetItem *> selected = list->selectedItems();
            QMenu menu(list);
            QAction *copyAction = menu.addAction(QStringLiteral("复制"));
            copyAction->setEnabled(!selected.isEmpty());
            if (menu.exec(list->viewport()->mapToGlobal(pos)) != copyAction)
                return;
            QStringList lines;
            lines.reserve(selected.size());
            for (const QListWidgetItem *item : selected)
                lines.append(item->text());
            QApplication::clipboard()->setText(lines.join(QLatin1Char('\n')));
        });
    };
    installLogCopyMenu(ui->lw_events);
    installLogCopyMenu(ui->lw_frames);

    m_statusTimer.setInterval(1000);
    connect(&m_statusTimer, &QTimer::timeout, this, &Iec104ClientDialog::updateStatus);
    m_statusTimer.start();

    // 连接/断开
    connect(ui->btn_connect, &QPushButton::clicked, this, &Iec104ClientDialog::onConnect);
    connect(ui->btn_disconnect, &QPushButton::clicked, this, &Iec104ClientDialog::onDisconnect);

    // 104 操作按钮
    connect(ui->btn_gi, &QPushButton::clicked, this, &Iec104ClientDialog::onGI);
    connect(ui->btn_timesync, &QPushButton::clicked, this, &Iec104ClientDialog::onTimeSync);
    connect(ui->btn_simu104_testframe, &QPushButton::clicked, this, &Iec104ClientDialog::onTestFrame);
    connect(ui->btn_simu104_reset, &QPushButton::clicked, this, &Iec104ClientDialog::onLinkReset);

    // 导入
    connect(ui->btn_import, &QPushButton::clicked, this, &Iec104ClientDialog::onImport);

    // 遥控 预置/执行/撤销
    connect(ui->btn_simu104_yk_preset_2, &QPushButton::clicked, this, &Iec104ClientDialog::onYkPreset);
    connect(ui->btn_simu104_yk_exec_2, &QPushButton::clicked, this, &Iec104ClientDialog::onYkExec);
    connect(ui->btn_simu104_yk_cancel_2, &QPushButton::clicked, this, &Iec104ClientDialog::onYkCancel);

    // 遥调 预置/执行/撤销
    connect(ui->btn_simu104_yt_preset, &QPushButton::clicked, this, &Iec104ClientDialog::onYtPreset);
    connect(ui->btn_simu104_yt_exec, &QPushButton::clicked, this, &Iec104ClientDialog::onYtExec);
    connect(ui->btn_simu104_yt_cancel, &QPushButton::clicked, this, &Iec104ClientDialog::onYtCancel);

    // 点表双击
    connect(ui->table_points, &QTableWidget::cellDoubleClicked,
            this, &Iec104ClientDialog::onRowDoubleClicked);

    // 筛选/搜索联动点表显示
    connect(ui->cmb_filter, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int) { applyFilter(); });
    connect(ui->le_search, &QLineEdit::textChanged,
            this, [this](const QString &) { applyFilter(); });

    // Iec104Client 信号
    connect(&m_client, &Iec104Client::stateChanged,
            this, &Iec104ClientDialog::onClientStateChanged);
    connect(&m_client, &Iec104Client::eventOccurred,
            this, &Iec104ClientDialog::onClientEvent);
    connect(&m_client, &Iec104Client::frameSent, this,
            [this](const QByteArray &raw) { appendFrame(raw, true); });
    connect(&m_client, &Iec104Client::frameReceived, this,
            [this](const QByteArray &raw) { appendFrame(raw, false); });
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

Iec104ClientDialog::~Iec104ClientDialog()
{
    // 先阻止界面回调；网络与工作线程由 Iec104Client 析构函数统一收尾。
    // 避免在这里额外投递异步 stopConnection，与紧随其后的线程退出产生竞态。
    m_statusTimer.stop();
    QObject::disconnect(&m_client, nullptr, this, nullptr);
}

// ---- 连接管理 ----

void Iec104ClientDialog::onConnect()
{
    const QString ip = ui->le_ip->text().trimmed();
    // 回环/本机地址仅用于本机调试，保留默认值时应先要求用户填写实际远动地址。
    const bool isLocalAddress =
        ip.isEmpty()
        || ip.compare(QStringLiteral("localhost"), Qt::CaseInsensitive) == 0
        || ip == QStringLiteral("127.0.0.1") || ip == QStringLiteral("::1");
    if (isLocalAddress) {
        QMessageBox::warning(this, QStringLiteral("连接"),
                             QStringLiteral("请填写实际的远动 IP 后再连接。"));
        ui->le_ip->setFocus();
        ui->le_ip->selectAll();
        return;
    }
    m_client.setAsduAddr(static_cast<quint16>(ui->sp_asdu->value()));
    m_client.connectTo(ip, ui->sp_port->value());
}

void Iec104ClientDialog::onDisconnect()
{
    m_client.disconnect();
}

// ---- 104 操作 ----

void Iec104ClientDialog::onGI()
{
    if (!m_client.isConnected()) {
        QMessageBox::information(this, "总召", "请先建立104连接。");
        return;
    }
    m_giInProgress = true;
    appendEvent(QStringLiteral("总召开始"));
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

void Iec104ClientDialog::onTestFrame()
{
    if (!m_client.isConnected()) {
        QMessageBox::information(this, "测试帧", "请先建立104连接。");
        return;
    }
    m_client.sendTestFrame();
}

void Iec104ClientDialog::onLinkReset()
{
    if (!m_client.isConnected()) {
        QMessageBox::information(this, "链路复位", "请先建立104连接。");
        return;
    }
    m_client.sendLinkReset();
}

// ---- 导入点表 ----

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
        ok = parser.parse(path).isSuccess();
        if (ok) {
            ClientPointMap pts;
            const QVector<YXInfo> yxList = parser.yxList();
            const QVector<YCInfo> ycList = parser.ycList();
            const QVector<YKInfo> ykList = parser.ykList();
            const QVector<YTInfo> ytList = parser.ytList();
            for (const YXInfo &p : yxList) {
                ClientPoint pt;
                pt.type = PointType::YX;
                pt.ioa = normalize104Ioa(PointType::YX, p.yxNo);
                pt.yxOn = false;
                pt.name = p.des;
                if (pt.ioa > 0)
                    pts.insert(pointKey(pt.type, pt.ioa), pt);
            }
            for (const YCInfo &p : ycList) {
                ClientPoint pt;
                pt.type = PointType::YC;
                pt.ioa = normalize104Ioa(PointType::YC, p.ycNo);
                pt.ycValue = 0.0f;
                pt.name = p.des;
                if (pt.ioa > 0)
                    pts.insert(pointKey(pt.type, pt.ioa), pt);
            }
            for (const YKInfo &p : ykList) {
                ClientPoint pt;
                pt.type = PointType::YK;
                pt.ioa = p.ykNo;
                pt.name = p.des;
                if (pt.ioa > 0)
                    pts.insert(pointKey(pt.type, pt.ioa), pt);
            }
            for (const YTInfo &p : ytList) {
                ClientPoint pt;
                pt.type = PointType::YT;
                pt.ioa = p.ytNo;
                pt.name = p.des;
                if (pt.ioa > 0)
                    pts.insert(pointKey(pt.type, pt.ioa), pt);
            }
            summary = QString("已从RCD导入 %1 个遥信、%2 个遥测、%3 个遥控、%4 个遥调")
                          .arg(yxList.size()).arg(ycList.size())
                          .arg(ykList.size()).arg(ytList.size());
            importPoints(pts, summary);
        }
    } else if (ext == "xlsx") {
        const auto parseResult = XlsxParser::parse(path);
        ok = parseResult.isSuccess();
        if (ok) {
            const XlsxPointTable &pointTable = parseResult.value();
            const auto &yxList = pointTable.yxPoints;
            const auto &ycList = pointTable.ycPoints;
            const auto &ykList = pointTable.ykPoints;
            ClientPointMap pts;
            int ykCnt = 0;
            for (const XlsxPoint &p : yxList) {
                ClientPoint pt;
                pt.type = PointType::YX;
                pt.ioa = normalize104Ioa(PointType::YX, p.id);
                pt.yxOn = false;
                pt.name = p.signalName;
                if (pt.ioa > 0)
                    pts.insert(pointKey(pt.type, pt.ioa), pt);
            }
            for (const XlsxPoint &p : ycList) {
                ClientPoint pt;
                pt.type = PointType::YC;
                pt.ioa = normalize104Ioa(PointType::YC, p.id);
                pt.ycValue = 0.0f;
                pt.name = p.signalName;
                if (pt.ioa > 0)
                    pts.insert(pointKey(pt.type, pt.ioa), pt);
            }
            // 遥控点一并导入（供遥控/遥调操作参照）
            for (const XlsxPoint &p : ykList) {
                ClientPoint pt;
                pt.type = PointType::YK;
                pt.name = p.signalName;
                pt.ioa = p.startIoa > 0 ? p.startIoa + p.id - 1 : p.id;
                if (pt.ioa > 0) {
                    pts.insert(pointKey(pt.type, pt.ioa), pt);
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

// ---- 遥控预置/执行/撤销 ----

void Iec104ClientDialog::onYkPreset()
{
    if (!m_client.isConnected()) {
        QMessageBox::information(this, "遥控", "请先建立104连接。");
        return;
    }
    if (m_client.isCommandBusy()) {
        QMessageBox::warning(this, "遥控", "命令通道繁忙，请等待上一条命令确认完成。");
        return;
    }

    bool fromCombo = false;
    const int rawIoa = readIoaFromCombo(ui->cmb_simu104_yk_ioa_2, &fromCombo);
    if (rawIoa <= 0) {
        QMessageBox::warning(this, "遥控", "请选择遥控点，或直接输入 IOA（1-16777215）。");
        return;
    }
    const bool withOffset = ui->chk_simu104_yk_offset_2->isChecked();
    // 勾选南瑞段偏移时，手输小地址可能本身已含偏移，发送前二次确认。
    if (withOffset && !confirmOffsetIfNeeded(rawIoa, fromCombo, QStringLiteral("遥控")))
        return;

    // 线上地址统一由策略换算：先做 24 位上限校验再加偏移，杜绝有符号溢出。
    quint32 wireIoa = 0;
    if (!simu104WireIoa(rawIoa, withOffset, &wireIoa)) {
        QMessageBox::warning(this, "遥控", "请输入有效的遥控 IOA（1-16777215）。");
        return;
    }

    const bool close = ui->rdo_simu104_control_close_2->isChecked();
    if (!m_client.sendRemoteSelect(wireIoa, close)) {
        QMessageBox::warning(this, "遥控", "命令未发出（命令通道繁忙或未连接）。");
        return;
    }

    m_cmdCtx.begin(wireIoa, false, true, false);
    // 先保存本次发送值，收到肯定确认后才转入 pending 上下文。
    m_lastCmdYkClose = close;
    appendEvent(QString("遥控预置发送 IOA=%1 %2").arg(wireIoa).arg(close ? "控合" : "控分"));
}

void Iec104ClientDialog::onYkExec()
{
    if (!m_client.isConnected()) {
        QMessageBox::information(this, "遥控", "请先建立104连接。");
        return;
    }
    if (m_client.isCommandBusy()) {
        QMessageBox::warning(this, "遥控", "命令通道繁忙，请等待上一条命令确认完成。");
        return;
    }

    bool fromCombo = false;
    const int rawIoa = readIoaFromCombo(ui->cmb_simu104_yk_ioa_2, &fromCombo);
    if (rawIoa <= 0) {
        QMessageBox::warning(this, "遥控", "请选择遥控点，或直接输入 IOA。");
        return;
    }
    quint32 wireIoa = 0;
    if (!simu104WireIoa(rawIoa, ui->chk_simu104_yk_offset_2->isChecked(), &wireIoa)) {
        QMessageBox::warning(this, "遥控", "请输入有效的遥控 IOA（1-16777215）。");
        return;
    }

    // 先做地址合法性校验再比对预置上下文，避免超范围输入得到误导性提示。
    if (m_pendingYkIoa != static_cast<int>(wireIoa)) {
        QMessageBox::warning(this, "遥控",
            QString("请先对 IOA=%1 执行遥控预置（且确认通过），再执行！").arg(wireIoa));
        return;
    }

    if (!m_client.sendRemoteExecute(wireIoa, m_pendingYkClose)) {
        QMessageBox::warning(this, "遥控", "命令未发出（命令通道繁忙或未连接）。");
        return;
    }

    m_cmdCtx.begin(wireIoa, false, false, false);
    appendEvent(QString("遥控执行发送 IOA=%1 %2")
                    .arg(wireIoa).arg(m_pendingYkClose ? "控合" : "控分"));
}

void Iec104ClientDialog::onYkCancel()
{
    if (!m_client.isConnected()) {
        QMessageBox::information(this, "遥控", "请先建立104连接。");
        return;
    }
    if (m_client.isCommandBusy()) {
        QMessageBox::warning(this, "遥控", "命令通道繁忙，请等待上一条命令确认完成。");
        return;
    }

    bool fromCombo = false;
    const int rawIoa = readIoaFromCombo(ui->cmb_simu104_yk_ioa_2, &fromCombo);
    if (rawIoa <= 0) {
        QMessageBox::warning(this, "遥控", "请选择遥控点，或直接输入 IOA。");
        return;
    }

    quint32 wireIoa = 0;
    if (!simu104WireIoa(rawIoa, ui->chk_simu104_yk_offset_2->isChecked(), &wireIoa)) {
        QMessageBox::warning(this, "遥控", "请输入有效的遥控 IOA（1-16777215）。");
        return;
    }

    if (!m_client.sendRemoteCancel(wireIoa,
            PowerComm::Iec104::toValue(PowerComm::Iec104::TypeId::SingleCommand))) {
        QMessageBox::warning(this, "遥控", "命令未发出（命令通道繁忙或未连接）。");
        return;
    }

    m_cmdCtx.begin(wireIoa, false, false, true);
    appendEvent(QString("遥控撤销发送 IOA=%1").arg(wireIoa));
}

// ---- 遥调预置/执行/撤销 ----

void Iec104ClientDialog::onYtPreset()
{
    if (!m_client.isConnected()) {
        QMessageBox::information(this, "遥调", "请先建立104连接。");
        return;
    }
    if (m_client.isCommandBusy()) {
        QMessageBox::warning(this, "遥调", "命令通道繁忙，请等待上一条命令确认完成。");
        return;
    }

    bool fromCombo = false;
    const int rawIoa = readIoaFromCombo(ui->cmb_simu104_yt_ioa, &fromCombo);
    if (rawIoa <= 0) {
        QMessageBox::warning(this, "遥调", "请选择遥调点，或直接输入 IOA（1-16777215）。");
        return;
    }
    const bool withOffset = ui->chk_simu104_yt_offset->isChecked();
    // 勾选南瑞段偏移时，手输小地址可能本身已含偏移，发送前二次确认。
    if (withOffset && !confirmOffsetIfNeeded(rawIoa, fromCombo, QStringLiteral("遥调")))
        return;

    // 线上地址统一由策略换算：先做 24 位上限校验再加偏移，杜绝有符号溢出。
    quint32 wireIoa = 0;
    if (!simu104WireIoa(rawIoa, withOffset, &wireIoa)) {
        QMessageBox::warning(this, "遥调", "请输入有效的遥调 IOA（1-16777215）。");
        return;
    }

    const float value = static_cast<float>(ui->spb_simu104_control_val->value());
    if (!m_client.sendSetpointCommand(wireIoa, value, true)) {
        QMessageBox::warning(this, "遥调", "命令未发出（命令通道繁忙或未连接）。");
        return;
    }

    // 否定确认不得覆盖之前已确认的预置值。
    m_lastCmdYtValue = value;
    m_cmdCtx.begin(wireIoa, true, true, false);
    appendEvent(QString("遥调预置发送 IOA=%1 值=%2").arg(wireIoa).arg(value, 0, 'f', 2));
}

void Iec104ClientDialog::onYtExec()
{
    if (!m_client.isConnected()) {
        QMessageBox::information(this, "遥调", "请先建立104连接。");
        return;
    }
    if (m_client.isCommandBusy()) {
        QMessageBox::warning(this, "遥调", "命令通道繁忙，请等待上一条命令确认完成。");
        return;
    }

    bool fromCombo = false;
    const int rawIoa = readIoaFromCombo(ui->cmb_simu104_yt_ioa, &fromCombo);
    if (rawIoa <= 0) {
        QMessageBox::warning(this, "遥调", "请选择遥调点，或直接输入 IOA。");
        return;
    }

    quint32 wireIoa = 0;
    if (!simu104WireIoa(rawIoa, ui->chk_simu104_yt_offset->isChecked(), &wireIoa)) {
        QMessageBox::warning(this, "遥调", "请输入有效的遥调 IOA（1-16777215）。");
        return;
    }

    // 先做地址合法性校验再比对预置上下文，避免超范围输入得到误导性提示。
    if (m_pendingYtIoa != static_cast<int>(wireIoa)) {
        QMessageBox::warning(this, "遥调",
            QString("请先对 IOA=%1 执行遥调预置（且确认通过），再执行！").arg(wireIoa));
        return;
    }

    if (!m_client.sendSetpointCommand(wireIoa, m_pendingYtValue, false)) {
        QMessageBox::warning(this, "遥调", "命令未发出（命令通道繁忙或未连接）。");
        return;
    }

    m_cmdCtx.begin(wireIoa, true, false, false);
    appendEvent(QString("遥调执行发送 IOA=%1 值=%2").arg(wireIoa).arg(m_pendingYtValue, 0, 'f', 2));
}

void Iec104ClientDialog::onYtCancel()
{
    if (!m_client.isConnected()) {
        QMessageBox::information(this, "遥调", "请先建立104连接。");
        return;
    }
    if (m_client.isCommandBusy()) {
        QMessageBox::warning(this, "遥调", "命令通道繁忙，请等待上一条命令确认完成。");
        return;
    }

    bool fromCombo = false;
    const int rawIoa = readIoaFromCombo(ui->cmb_simu104_yt_ioa, &fromCombo);
    if (rawIoa <= 0) {
        QMessageBox::warning(this, "遥调", "请选择遥调点，或直接输入 IOA。");
        return;
    }

    quint32 wireIoa = 0;
    if (!simu104WireIoa(rawIoa, ui->chk_simu104_yt_offset->isChecked(), &wireIoa)) {
        QMessageBox::warning(this, "遥调", "请输入有效的遥调 IOA（1-16777215）。");
        return;
    }

    if (!m_client.sendRemoteCancel(wireIoa,
            PowerComm::Iec104::toValue(PowerComm::Iec104::TypeId::ShortFloatSetpoint))) {
        QMessageBox::warning(this, "遥调", "命令未发出（命令通道繁忙或未连接）。");
        return;
    }

    m_cmdCtx.begin(wireIoa, true, false, true);
    appendEvent(QString("遥调撤销发送 IOA=%1").arg(wireIoa));
}

// ---- 点表交互 ----

void Iec104ClientDialog::onRowDoubleClicked(int row, int column)
{
    Q_UNUSED(column);
    if (row < 0 || row >= ui->table_points->rowCount())
        return;
    const QTableWidgetItem *ioaItem = ui->table_points->item(row, 0);
    const QTableWidgetItem *typeItem = ui->table_points->item(row, 2);
    if (!ioaItem || !typeItem)
        return;
    const int ioa = ioaItem->text().toInt();
    const int type = typeItem->data(Qt::UserRole).toInt();
    const quint64 key = pointKey(type, ioa);
    if (!m_points.contains(key))
        return;

    ClientPoint &pt = m_points[key];
    if (pt.type == PointType::YX) {
        const bool oldOn = pt.yxOn;
        pt.yxOn = !oldOn;
        if (m_client.isConnected())
            m_client.sendYX(static_cast<quint32>(ioa), pt.yxOn);
        appendEvent(QString("遥信变位 IOA=%1 %2→%3%4")
                        .arg(ioa).arg(oldOn ? "合" : "分").arg(pt.yxOn ? "合" : "分")
                        .arg(m_client.isConnected() ? "" : "（未连接，仅本地切换）"));
    } else if (pt.type == PointType::YC) {
        bool ok = false;
        const double v = QInputDialog::getDouble(this, "修改遥测值",
            QString("IOA=%1 遥测值：").arg(ioa),
            pt.ycValue, -1000000.0, 1000000.0, 3, &ok);
        if (!ok)
            return;
        pt.ycValue = static_cast<float>(v);
        if (m_client.isConnected())
            m_client.sendYC(static_cast<quint32>(ioa), pt.ycValue);
        appendEvent(QString("遥测修改值 IOA=%1 → %2").arg(ioa).arg(pt.ycValue, 0, 'f', 3));
    }
    updateRow(ioa, type);
}

// ---- Client 信号处理 ----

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
    ui->btn_simu104_testframe->setEnabled(connected);
    ui->btn_simu104_reset->setEnabled(connected);
    ui->btn_simu104_yk_preset_2->setEnabled(connected);
    ui->btn_simu104_yk_exec_2->setEnabled(connected);
    ui->btn_simu104_yk_cancel_2->setEnabled(connected);
    ui->btn_simu104_yt_preset->setEnabled(connected);
    ui->btn_simu104_yt_exec->setEnabled(connected);
    ui->btn_simu104_yt_cancel->setEnabled(connected);
    ui->le_ip->setEnabled(!connected && !connecting);
    ui->sp_port->setEnabled(!connected && !connecting);
    ui->sp_asdu->setEnabled(!connected && !connecting);
    if (!connected) {
        m_giInProgress = false;
        // 断线后在途命令的确认不会再回来，清空预置与在途上下文。
        flushPendingTableRebuild();
        m_pendingYkIoa = -1;
        m_pendingYtIoa = -1;
        m_cmdCtx.reset();
        updateStatus();
    }
}

void Iec104ClientDialog::onClientEvent(const QString &event)
{
    // 总召起止由界面统一记录，过滤协议层的同义事件，避免重复。
    if (event == QStringLiteral("发送总召") || event == QStringLiteral("总召结束")
        || (m_giInProgress && event == QStringLiteral("收到总召激活确认")))
        return;
    // 超时/中断/激活否定确认均视为总召流程终止，恢复逐点显示。
    if (event.contains(QStringLiteral("总召超时"))
        || event.contains(QStringLiteral("总召中断"))
        || event.contains(QStringLiteral("激活否定确认"))) {
        m_giInProgress = false;
        flushPendingTableRebuild();
    }
    appendEvent(event);
}

void Iec104ClientDialog::onCommandFinished(quint8 type, quint32 ioa, bool ok,
                                           const QString &desc, bool sequenced)
{
    const quint8 singleCommand = PowerComm::Iec104::toValue(PowerComm::Iec104::TypeId::SingleCommand);
    const quint8 setpointCommand = PowerComm::Iec104::toValue(PowerComm::Iec104::TypeId::ShortFloatSetpoint);
    if (type != singleCommand && type != setpointCommand)
        return;
    const bool isYt = (type == setpointCommand);
    if (sequenced) {
        // 该独立调试对话框不发起串联命令；若收到则只展示协议结果，
        // 不将其误认为对话框自身的单步预置/执行状态。
        appendEvent(QString("%1串联命令完成 IOA=%2：%3")
            .arg(isYt ? "遥调" : "遥控").arg(ioa).arg(desc));
        return;
    }
    // 仅处理 UI 自己发起的命令（按 IOA/类型匹配；无在途命令时不匹配任何回调，
    // 防止 IOA=0 的迟到确认被误认为本对话框发起的命令）。
    if (!m_cmdCtx.matches(ioa, isYt))
        return;
    // 取走本次命令语义后整体复位上下文，避免残留标志被后续回调误匹配。
    const bool wasPreset = m_cmdCtx.isPreset;
    const bool wasCancel = m_cmdCtx.isCancel;
    m_cmdCtx.reset();

    if (wasCancel) {
        if (ok) {
            if (isYt) {
                if (m_pendingYtIoa == static_cast<int>(ioa)) m_pendingYtIoa = -1;
            } else {
                if (m_pendingYkIoa == static_cast<int>(ioa)) m_pendingYkIoa = -1;
            }
            appendEvent(QString("%1撤销确认 IOA=%2").arg(isYt ? "遥调" : "遥控").arg(ioa));
        } else {
            appendEvent(QString("%1撤销未确认 IOA=%2（%3）")
                .arg(isYt ? "遥调" : "遥控").arg(ioa).arg(desc));
        }
        return;
    }

    if (wasPreset) {
        if (ok) {
            if (isYt) {
                m_pendingYtIoa = static_cast<int>(ioa);
                m_pendingYtValue = m_lastCmdYtValue;
            } else {
                m_pendingYkIoa = static_cast<int>(ioa);
                m_pendingYkClose = m_lastCmdYkClose;
            }
            appendEvent(QString("%1预置确认通过 IOA=%2，可执行")
                .arg(isYt ? "遥调" : "遥控").arg(ioa));
        } else {
            appendEvent(QString("%1预置被拒绝 IOA=%2（%3）")
                .arg(isYt ? "遥调" : "遥控").arg(ioa).arg(desc));
            QMessageBox::warning(this, isYt ? "遥调" : "遥控",
                QString("%1预置被拒绝（%2），请检查现场后重试。")
                    .arg(isYt ? "遥调" : "遥控").arg(desc));
        }
    } else {
        if (ok) {
            if (isYt) {
                if (m_pendingYtIoa == static_cast<int>(ioa))
                    m_pendingYtIoa = -1;
            } else {
                if (m_pendingYkIoa == static_cast<int>(ioa))
                    m_pendingYkIoa = -1;
            }
            appendEvent(QString("%1执行确认通过 IOA=%2，操作完成")
                .arg(isYt ? "遥调" : "遥控").arg(ioa));
        } else {
            appendEvent(QString("%1执行反馈否定/超时 IOA=%2（%3）")
                .arg(isYt ? "遥调" : "遥控").arg(ioa).arg(desc));
        }
    }

    highlightRow(static_cast<int>(ioa), isYt ? PointType::YT : PointType::YK);
}

void Iec104ClientDialog::onYXReceived(quint32 ioa, bool value, quint8 quality,
                                      const QDateTime &ts)
{
    Q_UNUSED(ts);
    ClientPoint pt;
    pt.type = PointType::YX;
    pt.ioa = static_cast<int>(ioa);
    pt.yxOn = value;
    pt.quality = quality;
    pt.updatedAt = QDateTime::currentDateTime();
    addReceivedPoint(pt);
    if (!m_giInProgress) {
        const ClientPoint &received =
            m_points.value(pointKey(PointType::YX, pt.ioa));
        appendEvent(QStringLiteral("收到遥信：点号=%1，名称=%2，值=%3")
                        .arg(pt.ioa).arg(received.name.isEmpty()
                                             ? QStringLiteral("—") : received.name,
                                         value ? QStringLiteral("合") : QStringLiteral("分")));
        highlightRow(pt.ioa, PointType::YX);
    }
}

void Iec104ClientDialog::onYCReceived(quint32 ioa, float value, quint8 quality,
                                      const QDateTime &ts)
{
    Q_UNUSED(ts);
    ClientPoint pt;
    pt.type = PointType::YC;
    pt.ioa = static_cast<int>(ioa);
    pt.ycValue = value;
    pt.quality = quality;
    pt.updatedAt = QDateTime::currentDateTime();
    addReceivedPoint(pt);
    if (!m_giInProgress) {
        const ClientPoint &received =
            m_points.value(pointKey(PointType::YC, pt.ioa));
        appendEvent(QStringLiteral("收到遥测：点号=%1，名称=%2，值=%3")
                        .arg(pt.ioa).arg(received.name.isEmpty()
                                             ? QStringLiteral("—") : received.name)
                        .arg(value, 0, 'f', 3));
        highlightRow(pt.ioa, PointType::YC);
    }
}

void Iec104ClientDialog::onGIComplete()
{
    if (m_giInProgress)
        appendEvent(QStringLiteral("总召结束"));
    m_giInProgress = false;
    // 总召期间累积的新点在此统一重建一次。
    flushPendingTableRebuild();
}

// ---- 筛选/搜索 ----

bool Iec104ClientDialog::rowPassesFilter(int row) const
{
    const QString typeText = ui->cmb_filter->currentText();
    bool visible = true;
    if (typeText != QStringLiteral("全部")) {
        const QTableWidgetItem *typeItem = ui->table_points->item(row, 2);
        visible = typeItem && typeItem->text() == typeText;
    }
    const QString search = ui->le_search->text().trimmed();
    if (visible && !search.isEmpty()) {
        // IOA、名称、类型、值任一列命中关键字即视为可见。
        visible = false;
        for (int c = 0; c < 4 && !visible; ++c) {
            if (const QTableWidgetItem *item = ui->table_points->item(row, c))
                visible = item->text().contains(search, Qt::CaseInsensitive);
        }
    }
    return visible;
}

void Iec104ClientDialog::applyFilter()
{
    for (int r = 0; r < ui->table_points->rowCount(); ++r)
        ui->table_points->setRowHidden(r, !rowPassesFilter(r));
}

// ---- 辅助方法 ----

void Iec104ClientDialog::updateConnectEnabled()
{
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
        // 顶部只展示累计帧数；逐帧内容不写入通信事件，避免总召时刷屏。
        ui->lbl_txrx->setText(QStringLiteral("发送：%1　接收：%2")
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
        while (ui->lw_events->count() > 900) {
            // QListWidget 移交 takeItem() 的所有权，用智能指针自动回收。
            std::unique_ptr<QListWidgetItem> removed(ui->lw_events->takeItem(0));
        }
        ui->lw_events->blockSignals(false);
    }
    ui->lw_events->scrollToBottom();
}

void Iec104ClientDialog::appendFrame(const QByteArray &raw, bool sent)
{
    if (raw.isEmpty() || !ui->lw_frames)
        return;

    const QString timestamp = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss.zzz"));
    const QString direction = sent ? QStringLiteral("TX") : QStringLiteral("RX");
    auto item = std::make_unique<QListWidgetItem>(
        QStringLiteral("[%1] %2  %3").arg(timestamp, direction,
            QString::fromLatin1(raw.toHex(' ').toUpper())));
    item->setForeground(sent ? QColor(0, 90, 180) : QColor(0, 130, 70));
    ui->lw_frames->addItem(item.release());

    // 限制日志规模，避免长时间运行或总召产生无界内存增长。
    constexpr int kMaxFrameLogRows = 2000;
    while (ui->lw_frames->count() > kMaxFrameLogRows) {
        std::unique_ptr<QListWidgetItem> removed(ui->lw_frames->takeItem(0));
    }
    ui->lw_frames->scrollToBottom();
}

quint64 Iec104ClientDialog::pointKey(int type, int ioa)
{
    return (static_cast<quint64>(static_cast<quint32>(type)) << 32)
        | static_cast<quint32>(ioa);
}

void Iec104ClientDialog::highlightRow(int ioa, int type)
{
    int row = m_rowByPoint.value(pointKey(type, ioa), -1);
    if (row < 0 && (type == PointType::YK || type == PointType::YT) && ioa > 0x6000)
        row = m_rowByPoint.value(pointKey(type, ioa - 0x6000), -1);
    if (row < 0 || row >= ui->table_points->rowCount())
        return;
    // 收到的数据必须可见并被定位；后续筛选条件变化时会重新应用过滤。
    ui->table_points->setRowHidden(row, false);
    ui->table_points->selectRow(row);
    ui->table_points->scrollToItem(ui->table_points->item(row, 0));
}

QString Iec104ClientDialog::valueText(const ClientPoint &pt) const
{
    if (pt.type == PointType::YX)
        return pt.yxOn ? QStringLiteral("合") : QStringLiteral("分");
    if (pt.type == PointType::YC)
        return QString::number(pt.ycValue, 'f', 3);
    return QStringLiteral("—");
}

void Iec104ClientDialog::fillPointRowItems(int row, const ClientPoint &pt)
{
    // QTableWidget 接管 item 所有权；创建阶段统一使用智能指针。
    auto setOwnedItem = [this, row](int column, const QString &text) {
        auto item = std::make_unique<QTableWidgetItem>(text);
        ui->table_points->setItem(row, column, item.release());
    };
    setOwnedItem(0, QString::number(pt.ioa));
    setOwnedItem(1, pt.name);
    setOwnedItem(2, pointTypeName(pt.type));
    ui->table_points->item(row, 2)->setData(Qt::UserRole, pt.type);
    setOwnedItem(3, valueText(pt));
    setOwnedItem(4, pt.quality & 0x80 ? QStringLiteral("BAD") : QStringLiteral("GOOD"));
    setOwnedItem(5, pt.updatedAt.isValid()
        ? pt.updatedAt.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz"))
        : QStringLiteral("—"));
}

void Iec104ClientDialog::refreshTable()
{
    ui->table_points->setRowCount(0);
    m_rowByPoint.clear();
    int r = 0;
    for (auto it = m_points.constBegin(); it != m_points.constEnd(); ++it) {
        const ClientPoint &pt = it.value();
        ui->table_points->insertRow(r);
        fillPointRowItems(r, pt);
        m_rowByPoint.insert(pointKey(pt.type, pt.ioa), r);
        ++r;
    }
    applyFilter();
}

void Iec104ClientDialog::addReceivedPoint(ClientPoint pt)
{
    const quint64 key = pointKey(pt.type, pt.ioa);
    const auto it = m_points.find(key);
    if (it != m_points.end()) {
        // 仅更新运行数据，保留导入的点名称。
        it->yxOn = pt.yxOn;
        it->ycValue = pt.ycValue;
        it->quality = pt.quality;
        it->updatedAt = pt.updatedAt;
        updateRow(it->ioa, it->type);
        return;
    }
    m_points.insert(key, pt);
    if (m_giInProgress) {
        // 总召期间新点只登记不刷新，避免逐点全表重建（O(n²)），结束后统一补建。
        m_pendingTableRebuild = true;
        return;
    }
    // 零散自发的未知点：增量追加单行，保持 O(1) 插入。
    const int r = ui->table_points->rowCount();
    ui->table_points->insertRow(r);
    fillPointRowItems(r, pt);
    m_rowByPoint.insert(key, r);
    ui->table_points->setRowHidden(r, !rowPassesFilter(r));
    // 自动学到的点也计入点表非空判断，影响连接按钮可用性。
    updateConnectEnabled();
}

void Iec104ClientDialog::flushPendingTableRebuild()
{
    if (!m_pendingTableRebuild)
        return;
    m_pendingTableRebuild = false;
    refreshTable();
    updateConnectEnabled();
}

void Iec104ClientDialog::updateRow(int ioa, int type)
{
    const quint64 key = pointKey(type, ioa);
    if (!m_points.contains(key))
        return;
    const ClientPoint &pt = m_points.value(key);
    const int row = m_rowByPoint.value(key, -1);
    if (row < 0 || row >= ui->table_points->rowCount())
        return;
    if (QTableWidgetItem *valItem = ui->table_points->item(row, 3))
        valItem->setText(valueText(pt));
    if (QTableWidgetItem *qItem = ui->table_points->item(row, 4))
        qItem->setText(pt.quality & 0x80
                           ? QStringLiteral("BAD") : QStringLiteral("GOOD"));
    if (QTableWidgetItem *timeItem = ui->table_points->item(row, 5))
        timeItem->setText(pt.updatedAt.isValid()
            ? pt.updatedAt.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz"))
            : QStringLiteral("—"));
}

void Iec104ClientDialog::importPoints(const ClientPointMap &points,
                                      const QString &summary)
{
    m_points = points;
    refreshTable();
    updateConnectEnabled();
    reloadControlPointCombos();
    appendEvent(summary);
    QMessageBox::information(this, "导入点表", summary);
}

// ---- 遥控/遥调 combo 填充 ----

void Iec104ClientDialog::reloadControlPointCombos()
{
    ui->cmb_simu104_yk_ioa_2->blockSignals(true);
    ui->cmb_simu104_yt_ioa->blockSignals(true);
    ui->cmb_simu104_yk_ioa_2->clear();
    ui->cmb_simu104_yt_ioa->clear();

    for (auto it = m_points.constBegin(); it != m_points.constEnd(); ++it) {
        const ClientPoint &pt = it.value();
        const int ioa = pt.ioa;
        if (pt.type == PointType::YK)
            ui->cmb_simu104_yk_ioa_2->addItem(
                QString("%1 - %2").arg(ioa).arg(pt.name), ioa);
        if (pt.type == PointType::YT)
            ui->cmb_simu104_yt_ioa->addItem(
                QString("%1 - %2").arg(ioa).arg(pt.name), ioa);
        // Excel 解析结果目前只提供 YK 列表，无法识别遥调，同时作为遥调候选点。
        if (pt.type == PointType::YK)
            ui->cmb_simu104_yt_ioa->addItem(
                QString("%1 - %2").arg(ioa).arg(pt.name), ioa);
    }

    ui->cmb_simu104_yk_ioa_2->setCurrentIndex(-1);
    ui->cmb_simu104_yt_ioa->setCurrentIndex(-1);
    ui->cmb_simu104_yk_ioa_2->blockSignals(false);
    ui->cmb_simu104_yt_ioa->blockSignals(false);
}

// ---- IOA 读取/偏移确认辅助 ----

int Iec104ClientDialog::readIoaFromCombo(QComboBox *combo, bool *fromCombo) const
{
    if (!combo) return 0;
    const QString text = combo->currentText().trimmed();
    const int selIdx = combo->currentIndex();
    const bool isFromCombo = selIdx >= 0
        && combo->itemText(selIdx) == text
        && combo->itemData(selIdx).canConvert<int>();
    if (fromCombo) *fromCombo = isFromCombo;
    bool ok = isFromCombo;
    int ioa = isFromCombo ? combo->itemData(selIdx).toInt() : 0;
    if (!isFromCombo)
        ioa = text.toInt(&ok);
    if (!ok || ioa <= 0) return 0;
    return ioa;
}

bool Iec104ClientDialog::confirmOffsetIfNeeded(int ioa, bool fromCombo, const QString &kind)
{
    // 仅拦手输小地址：点表选择的地址已按工程约定生成，无需重复确认。
    if (ioa < 0x6000 && !fromCombo) {
        const auto ans = QMessageBox::question(this, kind,
            QString("已勾选南瑞段偏移(+0x6000)，当前手动输入 IOA=%1。\n"
                    "若该值已含 0x6000 段偏移，将发送错误地址 0x%2。\n"
                    "是否确认发送？")
                .arg(ioa)
                .arg(ioa + 0x6000, 0, 16),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        return ans == QMessageBox::Yes;
    }
    return true;
}
