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
    ui->sp_bottom->setSizes({3000, 2000}); 

    ui->table_points->setColumnCount(5);
    ui->table_points->setHorizontalHeaderLabels(
        {QStringLiteral("IOA"), QStringLiteral("名称"), QStringLiteral("类型"),
         QStringLiteral("值"), QStringLiteral("品质")});
    ui->table_points->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    ui->table_points->setSelectionBehavior(QAbstractItemView::SelectRows);
    ui->table_points->setEditTriggers(QAbstractItemView::NoEditTriggers);
    ui->table_points->setAlternatingRowColors(true);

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
    connect(ui->btn_import_project, &QPushButton::clicked, this, &Iec104ClientDialog::onImportProject);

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

// ---- 104 操作 ----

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

void Iec104ClientDialog::onTestFrame()
{
    if (!m_client.isConnected()) {
        QMessageBox::information(this, "测试帧", "请先建立104连接。");
        return;
    }
    m_client.sendTestFrame();
    appendEvent("发送测试帧（TESTFR）");
}

void Iec104ClientDialog::onLinkReset()
{
    if (!m_client.isConnected()) {
        QMessageBox::information(this, "链路复位", "请先建立104连接。");
        return;
    }
    m_client.sendLinkReset();
    appendEvent("发送链路复位（RESET）");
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
            // 遥控点一并导入（供遥控/遥调操作参照）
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
    int yxCnt = 0, ycCnt = 0, ykCnt = 0, ytCnt = 0;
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
            // 遥控/遥调点；仅收录已带 104 段地址的点
            ioa = normalize104Ioa(mp.pointType, mp.ioa);
            if (ioa < 0x6000)
                continue;
            // 工程点表能区分遥控与遥调，保留原始类型供下拉框分类。
            pt.type = mp.pointType;
        } else {
            continue;
        }
        if (ioa <= 0)
            continue;
        pts.insert(ioa, pt);
        if (mp.pointType == PointType::YX) ++yxCnt;
        else if (mp.pointType == PointType::YC) ++ycCnt;
        else if (mp.pointType == PointType::YK) ++ykCnt;
        else ++ytCnt;
    }

    importPoints(pts, QString("已从当前工程导入 %1 个遥信、%2 个遥测、%3 个遥控、%4 个遥调")
                      .arg(yxCnt).arg(ycCnt).arg(ykCnt).arg(ytCnt));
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
    int ioa = readIoaFromCombo(ui->cmb_simu104_yk_ioa_2, &fromCombo);
    if (ioa <= 0) {
        QMessageBox::warning(this, "遥控", "请选择遥控点，或直接输入 IOA（1-16777215）。");
        return;
    }
    const int mappingIoa = ioa;
    if (ui->chk_simu104_yk_offset_2->isChecked()) {
        if (!confirmOffsetIfNeeded(ioa, fromCombo, "遥控"))
            return;
        ioa += 0x6000;
    }
    if (ioa <= 0 || ioa > 16777215) {
        QMessageBox::warning(this, "遥控", "请输入有效的遥控 IOA（1-16777215）。");
        return;
    }

    const bool close = ui->rdo_simu104_control_close_2->isChecked();
    if (!m_client.sendRemoteSelect(static_cast<quint32>(ioa), close)) {
        QMessageBox::warning(this, "遥控", "命令未发出（命令通道繁忙或未连接）。");
        return;
    }

    m_lastCmdIoa = static_cast<quint32>(ioa);
    // 先保存本次发送值，收到肯定确认后才转入 pending 上下文。
    m_lastCmdYkClose = close;
    m_lastCmdIsYt = false;
    m_lastCmdIsPreset = true;
    m_lastCmdIsCancel = false;
    Q_UNUSED(mappingIoa);
    appendEvent(QString("遥控预置发送 IOA=%1 %2").arg(ioa).arg(close ? "控合" : "控分"));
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
    int ioa = readIoaFromCombo(ui->cmb_simu104_yk_ioa_2, &fromCombo);
    if (ioa <= 0) {
        QMessageBox::warning(this, "遥控", "请选择遥控点，或直接输入 IOA。");
        return;
    }
    if (ui->chk_simu104_yk_offset_2->isChecked())
        ioa += 0x6000;

    if (m_pendingYkIoa != ioa) {
        QMessageBox::warning(this, "遥控",
            QString("请先对 IOA=%1 执行遥控预置（且确认通过），再执行！").arg(ioa));
        return;
    }

    if (ioa > 16777215) {
        QMessageBox::warning(this, "遥控", "请输入有效的遥控 IOA（1-16777215）。");
        return;
    }

    if (!m_client.sendRemoteExecute(static_cast<quint32>(ioa), m_pendingYkClose)) {
        QMessageBox::warning(this, "遥控", "命令未发出（命令通道繁忙或未连接）。");
        return;
    }

    m_lastCmdIoa = static_cast<quint32>(ioa);
    m_lastCmdIsYt = false;
    m_lastCmdIsPreset = false;
    m_lastCmdIsCancel = false;
    appendEvent(QString("遥控执行发送 IOA=%1 %2")
                    .arg(ioa).arg(m_pendingYkClose ? "控合" : "控分"));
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
    int ioa = readIoaFromCombo(ui->cmb_simu104_yk_ioa_2, &fromCombo);
    if (ioa <= 0) {
        QMessageBox::warning(this, "遥控", "请选择遥控点，或直接输入 IOA。");
        return;
    }
    if (ui->chk_simu104_yk_offset_2->isChecked())
        ioa += 0x6000;

    if (ioa > 16777215) {
        QMessageBox::warning(this, "遥控", "请输入有效的遥控 IOA（1-16777215）。");
        return;
    }

    if (!m_client.sendRemoteCancel(static_cast<quint32>(ioa), C_SC_NA_1)) {
        QMessageBox::warning(this, "遥控", "命令未发出（命令通道繁忙或未连接）。");
        return;
    }

    m_lastCmdIoa = static_cast<quint32>(ioa);
    m_lastCmdIsYt = false;
    m_lastCmdIsPreset = false;
    m_lastCmdIsCancel = true;
    appendEvent(QString("遥控撤销发送 IOA=%1").arg(ioa));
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
    int ioa = readIoaFromCombo(ui->cmb_simu104_yt_ioa, &fromCombo);
    if (ioa <= 0) {
        QMessageBox::warning(this, "遥调", "请选择遥调点，或直接输入 IOA（1-16777215）。");
        return;
    }
    const int mappingIoa = ioa;
    if (ui->chk_simu104_yt_offset->isChecked()) {
        if (!confirmOffsetIfNeeded(ioa, fromCombo, "遥调"))
            return;
        ioa += 0x6000;
    }
    if (ioa <= 0 || ioa > 16777215) {
        QMessageBox::warning(this, "遥调", "请输入有效的遥调 IOA（1-16777215）。");
        return;
    }

    const float value = static_cast<float>(ui->spb_simu104_control_val->value());
    if (!m_client.sendSetpointCommand(static_cast<quint32>(ioa), value, true)) {
        QMessageBox::warning(this, "遥调", "命令未发出（命令通道繁忙或未连接）。");
        return;
    }

    // 否定确认不得覆盖之前已确认的预置值。
    m_lastCmdYtValue = value;
    m_lastCmdIoa = static_cast<quint32>(ioa);
    m_lastCmdIsYt = true;
    m_lastCmdIsPreset = true;
    m_lastCmdIsCancel = false;
    Q_UNUSED(mappingIoa);
    appendEvent(QString("遥调预置发送 IOA=%1 值=%2").arg(ioa).arg(value, 0, 'f', 2));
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
    int ioa = readIoaFromCombo(ui->cmb_simu104_yt_ioa, &fromCombo);
    if (ioa <= 0) {
        QMessageBox::warning(this, "遥调", "请选择遥调点，或直接输入 IOA。");
        return;
    }
    if (ui->chk_simu104_yt_offset->isChecked())
        ioa += 0x6000;

    if (ioa > 16777215) {
        QMessageBox::warning(this, "遥调", "请输入有效的遥调 IOA（1-16777215）。");
        return;
    }

    if (m_pendingYtIoa != ioa) {
        QMessageBox::warning(this, "遥调",
            QString("请先对 IOA=%1 执行遥调预置（且确认通过），再执行！").arg(ioa));
        return;
    }

    if (!m_client.sendSetpointCommand(static_cast<quint32>(ioa), m_pendingYtValue, false)) {
        QMessageBox::warning(this, "遥调", "命令未发出（命令通道繁忙或未连接）。");
        return;
    }

    m_lastCmdIoa = static_cast<quint32>(ioa);
    m_lastCmdIsYt = true;
    m_lastCmdIsPreset = false;
    m_lastCmdIsCancel = false;
    appendEvent(QString("遥调执行发送 IOA=%1 值=%2").arg(ioa).arg(m_pendingYtValue, 0, 'f', 2));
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
    int ioa = readIoaFromCombo(ui->cmb_simu104_yt_ioa, &fromCombo);
    if (ioa <= 0) {
        QMessageBox::warning(this, "遥调", "请选择遥调点，或直接输入 IOA。");
        return;
    }
    if (ui->chk_simu104_yt_offset->isChecked())
        ioa += 0x6000;

    if (ioa > 16777215) {
        QMessageBox::warning(this, "遥调", "请输入有效的遥调 IOA（1-16777215）。");
        return;
    }

    if (!m_client.sendRemoteCancel(static_cast<quint32>(ioa), C_SE_NC_1)) {
        QMessageBox::warning(this, "遥调", "命令未发出（命令通道繁忙或未连接）。");
        return;
    }

    m_lastCmdIoa = static_cast<quint32>(ioa);
    m_lastCmdIsYt = true;
    m_lastCmdIsPreset = false;
    m_lastCmdIsCancel = true;
    appendEvent(QString("遥调撤销发送 IOA=%1").arg(ioa));
}

// ---- 点表交互 ----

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
    updateRow(ioa);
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
        m_pendingYkIoa = -1;
        m_pendingYtIoa = -1;
        updateStatus();
    }
}

void Iec104ClientDialog::onClientEvent(const QString &event)
{
    appendEvent(event);
}

void Iec104ClientDialog::onCommandFinished(quint8 type, quint32 ioa, bool ok,
                                           const QString &desc, bool silent)
{
    if (type != C_SC_NA_1 && type != C_SE_NC_1)
        return;
    const bool isYt = (type == C_SE_NC_1);
    if (silent) {
        appendEvent(QString("%1命令完成（自动化）IOA=%2：%3")
            .arg(isYt ? "遥调" : "遥控").arg(ioa).arg(desc));
        return;
    }
    // 仅处理 UI 自己发起的命令（按 IOA/类型匹配）
    if (ioa != m_lastCmdIoa || isYt != m_lastCmdIsYt)
        return;
    m_lastCmdIoa = 0;

    if (m_lastCmdIsCancel) {
        m_lastCmdIsCancel = false;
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

    if (m_lastCmdIsPreset) {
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

    highlightRow(static_cast<int>(ioa));
}

void Iec104ClientDialog::onYXReceived(quint32 ioa, bool value, quint8 quality,
                                      const QDateTime &ts)
{
    Q_UNUSED(ts);
    const int key = static_cast<int>(ioa);
    if (m_points.contains(key)) {
        ClientPoint &pt = m_points[key];
        const bool typeChanged = pt.type != PointType::YX;
        pt.type = PointType::YX;
        pt.yxOn = value;
        pt.quality = quality;
        // 类型冲突时需同时刷新类型列和控制点下拉框。
        if (typeChanged) {
            refreshTable();
            reloadControlPointCombos();
        } else {
            updateRow(key);
        }
    } else {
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
        const bool typeChanged = pt.type != PointType::YC;
        pt.type = PointType::YC;
        pt.ycValue = value;
        pt.quality = quality;
        if (typeChanged) {
            refreshTable();
            reloadControlPointCombos();
        } else {
            updateRow(key);
        }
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

// ---- 筛选/搜索 ----

void Iec104ClientDialog::applyFilter()
{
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
        while (ui->lw_events->count() > 900) {
            // QListWidget 移交 takeItem() 的所有权，用智能指针自动回收。
            std::unique_ptr<QListWidgetItem> removed(ui->lw_events->takeItem(0));
        }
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
    return QStringLiteral("—");
}

void Iec104ClientDialog::refreshTable()
{
    ui->table_points->setRowCount(0);
    int r = 0;
    for (auto it = m_points.constBegin(); it != m_points.constEnd(); ++it) {
        const ClientPoint &pt = it.value();
        ui->table_points->insertRow(r);
        // QTableWidget 接管 item 所有权；创建阶段统一使用智能指针。
        auto setOwnedItem = [this, r](int column, const QString &text) {
            auto item = std::make_unique<QTableWidgetItem>(text);
            ui->table_points->setItem(r, column, item.release());
        };
        setOwnedItem(0, QString::number(it.key()));
        setOwnedItem(1, pt.name);
        setOwnedItem(2, pointTypeName(pt.type));
        setOwnedItem(3, valueText(pt));
        setOwnedItem(4, pt.quality & 0x80 ? QStringLiteral("BAD") : QStringLiteral("GOOD"));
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
    reloadControlPointCombos();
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

// ---- 遥控/遥调 combo 填充 ----

void Iec104ClientDialog::reloadControlPointCombos()
{
    ui->cmb_simu104_yk_ioa_2->blockSignals(true);
    ui->cmb_simu104_yt_ioa->blockSignals(true);
    ui->cmb_simu104_yk_ioa_2->clear();
    ui->cmb_simu104_yt_ioa->clear();

    for (auto it = m_points.constBegin(); it != m_points.constEnd(); ++it) {
        const ClientPoint &pt = it.value();
        const int ioa = it.key();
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
    if (ioa < 0x6000 && !fromCombo) {
        const auto ans = QMessageBox::question(this, kind,
            QString("已勾选南瑞段偏移(+0x6000)，当前 IOA=%1%2。\n"
                    "若该值已含 0x6000 段偏移，将发送错误地址 0x%3。\n"
                    "是否确认发送？")
                .arg(ioa)
                .arg(fromCombo ? "（来自点表选择）" : "（手动输入）")
                .arg(ioa + 0x6000, 0, 16),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        return ans == QMessageBox::Yes;
    }
    return true;
}
