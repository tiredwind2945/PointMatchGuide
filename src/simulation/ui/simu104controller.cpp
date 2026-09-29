#include "projectdata/pointtypes.h"
#include "simulation/ui/simu104controller.h"
#include "store/facade/dbmanager.h"
#include "ui/helpers/simuuihelper.h"
#include "simulation/ui/simu104senddialog.h"
#include "simulation/core/simu104pointbuilder.h"
#include "simulation/models/simu104model.h"
#include "simulation/models/simu104filterproxy.h"
#include "ui/widgets/filterheaderview.h"
#include "logging/logcategories.h"
#include "simulation/core/simu104eventpolicy.h"
#include "simulation/core/simu104framepolicy.h"
#include "ui/widgets/framepreviewwidget.h"
#include "ui/widgets/communicationeventwidget.h"

#include <QMessageBox>
#include <QInputDialog>
#include <QMenu>
#include <QHeaderView>
#include <QComboBox>
#include <QLineEdit>
#include <QPushButton>
#include <QTableView>
#include <QIntValidator>
#include <QItemSelectionModel>
#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QRadioButton>
#include <QSplitter>

Simu104Controller::Simu104Controller(const Simu104View &view, QWidget *window)
    : QObject(window)
    , m_view(view)
    , m_window(window)
{
}

Simu104Controller::~Simu104Controller() = default;

void Simu104Controller::init()
{
    m_view.sp_simu104_bottom->setSizes(QList<int>() << 4000 << 6000);

    // ===== IEC104 Client =====
    m_view.lsw_simu104_frames->configure(simu104FrameFunctionFilters(), QStringLiteral("IEC104报文"));
    for (auto &client : m_clients) {
        client = new Iec104Client(this);
    connect(client, &Iec104Client::stateChanged,
            this, &Simu104Controller::onClientStateChanged);
    connect(client, &Iec104Client::eventOccurred,
            this, &Simu104Controller::onClientEvent);
    connect(client, &Iec104Client::frameSent, this,
            [this, client](const QByteArray &raw) {
                if (client != m_client) return;
                m_view.lsw_simu104_frames->enqueueFrame(
                    raw, true, raw.size(), {}, simu104FrameFunction(raw, m_giInProgress));
            });
    connect(client, &Iec104Client::frameReceived, this,
            [this, client](const QByteArray &raw) {
                if (client != m_client) return;
                m_view.lsw_simu104_frames->enqueueFrame(
                    raw, false, raw.size(), {}, simu104FrameFunction(raw, m_giInProgress));
            });
    connect(client, &Iec104Client::yxDataReceived,
            this, &Simu104Controller::onYXReceived);
    connect(client, &Iec104Client::ycDataReceived,
            this, &Simu104Controller::onYCReceived);
    connect(client, &Iec104Client::initializationComplete,
            this, [this, client] { if (client == m_client) emit initializationComplete(); });
    connect(client, &Iec104Client::commandFinished,
            this, &Simu104Controller::onCommandFinished);

    }
    m_client = m_clients[0];

    // ===== 状态栏定时刷新：在线时间 / 收发报文计数 =====
    m_statusTimer = new QTimer(this);
    m_statusTimer->setInterval(1000);
    connect(m_statusTimer, &QTimer::timeout, this, [this]() {
        if (!m_client || !m_view.lbl_simu104_online || !m_view.lbl_simu104_txrx) return;
        const qint64 secs = m_client->onlineSeconds();
        if (m_view.lbl_simu104_online) {
            m_view.lbl_simu104_online->setText(
                QString("%1:%2:%3")
                    .arg(static_cast<int>(secs / 3600), 2, 10, QLatin1Char('0'))
                    .arg(static_cast<int>((secs % 3600) / 60), 2, 10, QLatin1Char('0'))
                    .arg(static_cast<int>(secs % 60), 2, 10, QLatin1Char('0')));
        }
        if (m_view.lbl_simu104_txrx) {
            m_view.lbl_simu104_txrx->setText(
                QString("%1 / %2").arg(m_client->txCount()).arg(m_client->rxCount()));
        }
    });
    m_statusTimer->start();

    // ===== 104 点表 Model + Proxy =====
    m_model = new Simu104Model(this);
    m_proxy = new Simu104FilterProxy(this);
    m_proxy->setSourceModel(m_model);

    // 注：点表值变化不再逐条记入事件日志——手动发送的日志由 Iec104Client::sendYX/sendYC 的
    //     eventOccurred 提供，避免总召/遥测连续变化时事件列表被刷屏。

    // 总召事件由页面统一记录；期间不逐点刷通信事件与表格选中状态。
    for (auto *client : m_clients) {
    connect(client, &Iec104Client::generalInterrogationStarted,
            this, [this, client]() {
        if (client != m_client) return;
        m_giInProgress = true;
        appendEvent(QStringLiteral("总召开始"));
    });
    connect(client, &Iec104Client::generalInterrogationComplete,
            this, [this, client]() {
        if (client != m_client) return;
        if (m_proxy) {
            m_proxy->refresh();
            resizeTableColumnsToContents(m_view.tbv_simu104);
        }
        if (m_giInProgress)
            appendEvent(QStringLiteral("总召结束"));
        m_giInProgress = false;
    });
    }

    m_view.tbv_simu104->setModel(m_proxy);
    // 表头过滤行：先替换表头，再应用列宽策略；逐列输入即时过滤；
    // 右键菜单含隐藏/显示列、复制列名，替代原 setupTableHeaderContextMenu
    auto *filterHeader = new FilterHeaderView(Qt::Horizontal, m_view.tbv_simu104);
    m_view.tbv_simu104->setHorizontalHeader(filterHeader);
    connect(filterHeader, &FilterHeaderView::filterTextChanged,
            m_proxy, &ColumnFilterProxyModel::setColumnFilter);
    // 模拟点表只需要逐列过滤；关闭排序及排序指示，避免总召批量刷新时行持续重排。
    filterHeader->setSortIndicatorShown(false);
    m_view.tbv_simu104->setSortingEnabled(false);
    m_view.tbv_simu104->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    connect(m_view.tbv_simu104, &QTableView::doubleClicked,
            this, &Simu104Controller::onTableDoubleClicked);
    // 右键菜单：人工确认（已完成/未完成/清除）
    m_view.tbv_simu104->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_view.tbv_simu104, &QTableView::customContextMenuRequested,
            this, &Simu104Controller::onTableContextMenu);

    // ===== 筛选栏 =====
    m_view.cmb_simu104_type->addItems({"全部", "遥信", "遥测", "遥控", "遥调"});
    m_view.cmb_simu104_ied->addItem("全部");

    // 搜索框按回车或点"查询"才生效（类型/IED 下拉仍即时过滤），
    // 避免"查询"按钮与输入框逐字过滤完全等效
    connect(m_view.le_simu104_search, &QLineEdit::returnPressed,
            this, &Simu104Controller::onFilterChanged);
    connect(m_view.cmb_simu104_type, &QComboBox::currentTextChanged,
            this, &Simu104Controller::onFilterChanged);
    connect(m_view.cmb_simu104_ied, &QComboBox::currentTextChanged,
            this, &Simu104Controller::onFilterChanged);
    connect(m_view.btn_simu104_query, &QPushButton::clicked,
            this, &Simu104Controller::onFilterChanged);
    connect(m_view.btn_simu104_refresh, &QPushButton::clicked, this, [this]() {
        // 刷新 IP 标签 + 点表 + IED 下拉
        refreshIpLabels();
        reloadFromDB();
    });

    // ===== 事件日志右键菜单 =====

    // ===== 连接按钮 =====
    connect(m_view.btn_simu104_connect, &QPushButton::clicked,
            this, &Simu104Controller::onConnect);
    connect(m_view.btn_simu104_disconnect, &QPushButton::clicked,
            this, &Simu104Controller::onDisconnect);
    connect(m_view.btn_simu104_reconnect, &QPushButton::clicked,
            this, &Simu104Controller::onReconnect);

    // ===== 104 操作按钮 =====
    connect(m_view.btn_simu104_gi, &QPushButton::clicked,
            this, &Simu104Controller::onGI);
    connect(m_view.btn_simu104_timesync, &QPushButton::clicked,
            this, &Simu104Controller::onTimeSync);
    connect(m_view.btn_simu104_testframe, &QPushButton::clicked,
            this, &Simu104Controller::onTestFrame);
    connect(m_view.btn_simu104_reset, &QPushButton::clicked,
            this, &Simu104Controller::onLinkReset);

    // ===== 遥控按钮 =====
    connect(m_view.btn_simu104_yk_preset, &QPushButton::clicked,
            this, &Simu104Controller::onYkPreset);
    connect(m_view.btn_simu104_yk_exec, &QPushButton::clicked,
            this, &Simu104Controller::onYkExecute);
    connect(m_view.btn_simu104_yk_cancel, &QPushButton::clicked,
            this, &Simu104Controller::onYkCancel);

    // ===== 遥控/遥调按钮 =====
    connect(m_view.btn_simu104_yt_preset, &QPushButton::clicked,
            this, &Simu104Controller::onYtPreset);
    connect(m_view.btn_simu104_yt_exec, &QPushButton::clicked,
            this, &Simu104Controller::onYtExecute);
    connect(m_view.btn_simu104_yt_cancel, &QPushButton::clicked,
            this, &Simu104Controller::onYtCancel);

    // 遥控/遥调点下拉：可选项来自点表（point_type=遥控/遥调），也可手输自定义 IOA
    reloadControlPointCombos();

    // 初始化连接状态 UI（断开：操作按钮禁用、状态标签置红）
    onClientStateChanged(Iec104Client::Disconnected);
}

bool Simu104Controller::isClientConnected() const
{
    return m_client && m_client->isConnected();
}

bool Simu104Controller::sendRemoteControl(int ioa, bool close)
{
    if (!m_client || !m_client->isConnected()) return false;
    // 客户端内部自动串联 选择→执行（选择确认后才发执行），忙时排队不丢命令
    return m_client->sendRemoteControl(static_cast<quint32>(ioa), close);
}

bool Simu104Controller::sendSetpoint(int ioa, double value)
{
    if (!m_client || !m_client->isConnected()) return false;
    return m_client->sendSetpoint(static_cast<quint32>(ioa),
                                  static_cast<float>(value));
}

void Simu104Controller::reloadFromDB()
{
    if (!m_model) return;
    int projectId = DBManager::instance().isProjectOpen()
                     ? DBManager::instance().currentProjectId() : 0;
    if (projectId <= 0) return;

    loadProjectPoints(projectId);
    resizeTableColumnsToContents(m_view.tbv_simu104);
    reloadComboItems(m_view.cmb_simu104_ied, m_model->uniqueIEDNames());
    reloadControlPointCombos();
    onFilterChanged();
}

void Simu104Controller::loadProjectPoints(int projectId)
{
    if (!m_model || projectId <= 0) {
        if (m_model)
            m_model->loadPoints({});
        return;
    }

    DBManager &database = DBManager::instance();
    m_model->loadPoints(buildSimu104Points(
        database.loadRcdPoints(projectId),
        database.loadPointMappings(projectId)));
}

// 用点表中的遥控/遥调点填充 IOA 下拉框（显示 "IOA - 名称"，data=IOA）
void Simu104Controller::reloadControlPointCombos()
{
    if (!m_view.cmb_simu104_yk_ioa || !m_view.cmb_simu104_yt_ioa) return;
    m_view.cmb_simu104_yk_ioa->blockSignals(true);
    m_view.cmb_simu104_yt_ioa->blockSignals(true);
    m_view.cmb_simu104_yk_ioa->clear();
    m_view.cmb_simu104_yt_ioa->clear();

    if (m_model) {
        for (int i = 0; i < m_model->pointCount(); ++i) {
            const auto &pt = m_model->pointAt(i);
            if (pt.pointType == PointType::YK)
                m_view.cmb_simu104_yk_ioa->addItem(
                    QString("%1 - %2").arg(pt.ioa).arg(pt.rcdName), pt.ioa);
            else if (pt.pointType == PointType::YT)
                m_view.cmb_simu104_yt_ioa->addItem(
                    QString("%1 - %2").arg(pt.ioa).arg(pt.rcdName), pt.ioa);
        }
    }
    m_view.cmb_simu104_yk_ioa->setCurrentIndex(-1);
    m_view.cmb_simu104_yt_ioa->setCurrentIndex(-1);
    m_view.cmb_simu104_yk_ioa->blockSignals(false);
    m_view.cmb_simu104_yt_ioa->blockSignals(false);
}

void Simu104Controller::shutdown()
{
    for (auto *client : m_clients)
        if (client) client->disconnect();
    m_view.lsw_simu104_frames->discardPending();
    if (m_model) m_model->loadPoints({});
    reloadControlPointCombos();   // 点表已清空，下拉随之清空
    // 清理筛选下拉，避免残留上一工程的 IED 项
    if (m_view.cmb_simu104_ied) {
        m_view.cmb_simu104_ied->blockSignals(true);
        m_view.cmb_simu104_ied->clear();
        m_view.cmb_simu104_ied->addItem("全部");
        m_view.cmb_simu104_ied->blockSignals(false);
    }
    if (m_view.cmb_simu104_type) {
        m_view.cmb_simu104_type->blockSignals(true);
        m_view.cmb_simu104_type->clear();
        m_view.cmb_simu104_type->addItems({"全部", "遥信", "遥测", "遥控", "遥调"});
        m_view.cmb_simu104_type->blockSignals(false);
    }
    m_view.le_simu104_search->clear();
}

void Simu104Controller::refreshIpLabels()
{
    int projectId = DBManager::instance().isProjectOpen()
                     ? DBManager::instance().currentProjectId() : 0;
    const Iec104Config cfg = DBManager::instance().loadIec104Config(projectId);

    if (m_view.lbl_simu104_ip)
        m_view.lbl_simu104_ip->setText(QStringLiteral("系统自动选路"));
    if (m_view.lbl_simu104_remoteip)
        m_view.lbl_simu104_remoteip->setText(
            cfg.remoteIp.isEmpty() ? "---"
                                   : QString("%1:%2").arg(cfg.remoteIp).arg(cfg.remotePort));
}

void Simu104Controller::appendEvent(const QString &event)
{
    m_view.lsw_simu104_events->appendEvent(event);
    // 模拟器业务事件同步写入系统日志（log.sim），便于事后排查
    qCInfo(PointMatchGuide::Logging::simulationCategory, "%s", qUtf8Printable(event));
}

bool Simu104Controller::anyChannelActive() const
{
    for (auto state : m_channelStates)
        if (state != Iec104Client::Disconnected)
            return true;
    return false;
}

void Simu104Controller::onConnect()
{
    if (!m_client || anyChannelActive()) return;
    const int projectId = DBManager::instance().currentProjectId();
    const auto cfg = DBManager::instance().loadIec104Config(projectId);
    auto channels = cfg.channels;
    if (channels.isEmpty())
        channels.append({cfg.remoteIp, true});
    if (channels.size() > 4 || cfg.activeChannel < 0 || cfg.activeChannel >= channels.size()
        || !channels.at(cfg.activeChannel).enabled) {
        QMessageBox::warning(m_window, "104 连接", "当前通道配置无效，请重新保存通道配置。");
        return;
    }
    for (const auto &channel : channels) {
        if (channel.enabled && channel.remoteIp.trimmed().isEmpty()) {
            QMessageBox::warning(m_window, "104 连接", "已启用通道的远动机 IP 不能为空。");
            return;
        }
    }
    m_client = m_clients[cfg.activeChannel];
    m_pendingYkIoa = m_pendingYtIoa = -1;
    m_lastCmdIoa = 0;
    m_giInProgress = false;
    m_view.lsw_simu104_frames->discardPending();
    if (projectId > 0 && m_model) loadProjectPoints(projectId);
    refreshIpLabels();
    for (int i = 0; i < channels.size(); ++i) {
        if (!channels.at(i).enabled) continue;
        auto *client = m_clients[i];
        client->setAsduAddr(static_cast<quint16>(cfg.asdu));
        client->setCommandTimeoutMs(cfg.timeout > 0 ? cfg.timeout : 3000);
        client->setCommandFormat(cfg.scoFormat == 1
            ? Iec104Client::CmdFormatNARI : Iec104Client::CmdFormatStandard);
        client->setLocalAddress({});
        client->connectTo(channels.at(i).remoteIp, cfg.remotePort);
    }
}

void Simu104Controller::onDisconnect()
{
    for (auto *client : m_clients)
        if (client) client->disconnect();
}

void Simu104Controller::connectChannel()
{
    onConnect();
}

void Simu104Controller::disconnectChannel()
{
    onDisconnect();
}

void Simu104Controller::onReconnect()
{
    if (m_client)
        m_client->reconnect();
}

void Simu104Controller::onGI()
{
    if (!m_client || !m_client->isConnected()) {
        QMessageBox::warning(m_window, "提示", "请先建立104连接");
        return;
    }
    m_client->sendGeneralInterrogation();
}

void Simu104Controller::onTimeSync()
{
    if (!m_client || !m_client->isConnected()) {
        QMessageBox::warning(m_window, "提示", "请先建立104连接");
        return;
    }
    m_client->sendClockSync();
}

void Simu104Controller::onTestFrame()
{
    if (!m_client || !m_client->isConnected()) {
        QMessageBox::warning(m_window, "提示", "请先建立104连接");
        return;
    }
    m_client->sendTestFrame();
}

void Simu104Controller::onLinkReset()
{
    if (!m_client || !m_client->isConnected()) {
        QMessageBox::warning(m_window, "提示", "请先建立104连接");
        return;
    }
    m_client->sendLinkReset();
}

// 遥控/遥调 预置或执行 公共逻辑（preset=预置, yt=遥调）
void Simu104Controller::sendControl(bool preset, bool yt)
{
    const QString kind = yt ? "遥调" : "遥控";
    if (!m_client || !m_client->isConnected()) {
        QMessageBox::information(m_window, kind, "请先建立104连接");
        return;
    }
    // 从下拉框取 IOA：选中项且文本未改动时用其 data；
    // 手动改动过文本框（先选后改/直接手输）一律以输入框文本为准，
    // 避免旧选中项的 IOA 静默覆盖手输值导致误发到错误对象
    QComboBox *ioaCmb = yt ? m_view.cmb_simu104_yt_ioa : m_view.cmb_simu104_yk_ioa;
    const QString text = ioaCmb->currentText().trimmed();
    const int selIdx = ioaCmb->currentIndex();
    const bool fromCombo = selIdx >= 0
        && ioaCmb->itemText(selIdx) == text
        && ioaCmb->itemData(selIdx).canConvert<int>();
    bool ok = fromCombo;
    int ioa = fromCombo ? ioaCmb->itemData(selIdx).toInt() : 0;
    if (!fromCombo)
        ioa = text.toInt(&ok);
    if (!ok || ioa <= 0) {
        QMessageBox::warning(m_window, kind,
            QString("请选择%1点，或直接输入 IOA（1-16777215）").arg(kind));
        return;
    }
    // 南瑞遥控/遥调段偏移（可选）：勾选后输入值为段内点号，发送时自动 +0x6000
    const QCheckBox *offsetChk = yt ? m_view.chk_simu104_yt_offset : m_view.chk_simu104_yk_offset;
    // 记录未加偏移的 RCD 换算 IOA；现场确认按该地址回写 RCD 聚合映射。
    // 厂家段偏移只影响线上发送地址，不改变 RCD 点位身份。
    const int mappingIoa = ioa;
    if (offsetChk && offsetChk->isChecked()) {
        // 双重偏移防护：点表下拉中的 IOA 可能已含 0x6000 段偏移，手输值也可能已含偏移，
        // 再叠加会发出错误地址，发送前需用户确认（撤销路径共用同一确认）
        if (!confirmOffsetIfNeeded(ioa, fromCombo, kind))
            return;
        ioa += 0x6000;
    }
    if (ioa <= 0 || ioa > 16777215) {
        QMessageBox::warning(m_window, kind, QString("请输入有效的%1IOA（1-16777215）").arg(kind));
        return;
    }
    const QString op = preset ? "预置" : "执行";

    QString sentDesc;
    bool sent = false;
    if (yt) {
        // 执行前必须已对该 IOA 完成预置（选择-执行 状态机，预置肯定确认后置位）
        if (!preset && m_pendingYtIoa != ioa) {
            QMessageBox::warning(m_window, kind,
                QString("请先对 IOA=%1 执行遥调预置（且确认通过），再执行！").arg(ioa));
            return;
        }
        if (!requireLoginReauth(kind + op, ioa)) {
            appendEvent(QString("%1已取消（未通过二次认证）IOA=%2").arg(kind + op).arg(ioa));
            return;
        }
        // 执行必须复用预置时的设定值（装置按预置值校验执行，值不一致会被拒绝）；
        // 预置阶段取输入框当前值，执行阶段取预置时记录的值
        const float value = preset
            ? static_cast<float>(m_view.spb_simu104_control_val->value())
            : m_pendingYtValue;
        // 遥调：预置/执行 通过 SEP 的 S/E 位区分
        sent = m_client->sendSetpointCommand(static_cast<quint32>(ioa), value, preset);
        // 发送日志由 Iec104Client::sendCmdStep 统一记录，此处不再重复
        sentDesc = QString("遥调值=%1").arg(value);
    } else {
        // 执行前必须已对该 IOA 完成预置
        if (!preset && m_pendingYkIoa != ioa) {
            QMessageBox::warning(m_window, kind,
                QString("请先对 IOA=%1 执行遥控预置（且确认通过），再执行！").arg(ioa));
            return;
        }
        // 控制操作存在风险：发送前复核当前登录用户口令（60 秒内不重复询问）。
        if (!requireLoginReauth(kind + op, ioa)) {
            appendEvent(QString("遥控已取消（未通过二次认证）IOA=%1").arg(ioa));
            return;
        }
        // 控分/控合：读取单选按钮，未选定时默认控分
        const bool close = m_view.rdo_simu104_control_close->isChecked();
        if (preset)
            sent = m_client->sendRemoteSelect(static_cast<quint32>(ioa), close);
        else
            sent = m_client->sendRemoteExecute(static_cast<quint32>(ioa), close);
        // 发送日志由 Iec104Client::sendCmdStep 统一记录，此处不再重复
        sentDesc = close ? "控合" : "控分";
    }

    if (!sent) {
        // 未连接或命令通道繁忙（上一条命令尚未确认）
        appendEvent(QString("%1%2 未发出 IOA=%3（命令通道繁忙或未连接）").arg(kind).arg(op).arg(ioa));
        QMessageBox::warning(m_window, kind,
            "命令未发出：请先等待上一条命令确认完成后再试。");
        return;
    }

    // 遥调预置：记录实际发送的设定值（执行阶段复用，保证预置/执行值一致）
    if (yt && preset)
        m_pendingYtValue = static_cast<float>(m_view.spb_simu104_control_val->value());

    // 记录本次 UI 命令上下文：预置确认回调据此置 pending，否定/超时据此提示
    m_lastCmdIoa = static_cast<quint32>(ioa);
    m_lastCmdIsYt = yt;
    m_lastCmdIsPreset = preset;

    // 仅"执行"后询问现场响应（预置/选择不会动作现场设备）；
    // 确认结果写回 point_mapping，验收报告页可见
    if (!preset) {
        const auto ans = QMessageBox::question(m_window, "现场确认",
            QString("%1 %2 IOA=%3 已发送（%4）。现场设备是否响应正常？")
                .arg(kind, op).arg(ioa).arg(sentDesc),
            QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel);
        if (ans == QMessageBox::Yes)
            writeManualResultToDb(mappingIoa, "PASS", sentDesc,
                                  yt ? PointType::YT : PointType::YK);
        else if (ans == QMessageBox::No)
            writeManualResultToDb(mappingIoa, "FAIL", sentDesc,
                                  yt ? PointType::YT : PointType::YK);
    }
}

// 遥控/遥调命令完成回调：预置肯定确认后置 pending；否定/超时给出提示。
// PowerCommCore 的 sequenced 只表示“客户端自动串联的多步命令”。本产品目前仅对点
// 引擎使用串联入口，因此产品策略是仅记日志，不弹窗、不参与 UI 预置门控。
void Simu104Controller::onCommandFinished(quint8 type, quint32 ioa, bool ok,
                                          const QString &desc, bool sequenced)
{
    if (sender() && sender() != m_client) return;
    const quint8 singleCommand = PowerComm::Iec104::toValue(PowerComm::Iec104::TypeId::SingleCommand);
    const quint8 setpointCommand = PowerComm::Iec104::toValue(PowerComm::Iec104::TypeId::ShortFloatSetpoint);
    if (type != singleCommand && type != setpointCommand)
        return;
    const bool isYt = (type == setpointCommand);
    if (sequenced) {
        // 对点引擎使用的串联命令完成：仅记录日志。
        // 注意：若此前用户手动撤销抢占了对点引擎命令（sendCancel 已置 m_lastCmdIsCancel），
        // 撤销确认会保留 sequenced 标志回到这里，必须一并复位撤销上下文，
        // 否则残留标志会让
        // 后续手动命令的确认被误当作"撤销确认"处理。
        if (m_lastCmdIsCancel && ioa == m_lastCmdIoa) {
            m_lastCmdIsCancel = false;
            m_lastCmdIoa = 0;
            appendEvent(QString("%1撤销确认 IOA=%2（抢占自动化命令）")
                .arg(isYt ? "遥调" : "遥控").arg(ioa));
        } else {
            appendEvent(QString("%1命令完成（自动化）IOA=%2：%3")
                .arg(isYt ? "遥调" : "遥控").arg(ioa).arg(desc));
        }
        return;
    }
    // 仅处理 UI 自己发起的命令（按 IOA/类型匹配，避免误配其它来源确认）
    if (ioa != m_lastCmdIoa || isYt != m_lastCmdIsYt)
        return;
    m_lastCmdIoa = 0;

    if (m_lastCmdIsCancel) {
        m_lastCmdIsCancel = false;
        if (ok) {
            // 撤销确认：清除该 IOA 的预置状态，撤销后需重新预置才能执行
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
            // 预置确认通过：记录 pending，允许后续执行
            if (isYt) m_pendingYtIoa = static_cast<int>(ioa);
            else m_pendingYkIoa = static_cast<int>(ioa);
            appendEvent(QString("%1预置确认通过 IOA=%2，可执行").arg(isYt ? "遥调" : "遥控").arg(ioa));
        } else {
            appendEvent(QString("%1预置被拒绝 IOA=%2（%3）").arg(isYt ? "遥调" : "遥控").arg(ioa).arg(desc));
            QMessageBox::warning(m_window, isYt ? "遥调" : "遥控",
                QString("%1预置被拒绝（%2），请检查现场后重试。")
                    .arg(isYt ? "遥调" : "遥控").arg(desc));
        }
    } else {
        if (ok) {
            // 执行肯定确认：清除该 IOA 的预置状态——每次遥控/遥调操作都须重新预置，
            // 避免同一 IOA 在未重新选择的情况下无限重复执行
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
            // 执行否定/超时：仅记录日志（验收结果以"现场确认"对话框为准）；
            // 保留预置状态，允许直接重试执行
            appendEvent(QString("%1执行反馈否定/超时 IOA=%2（%3）")
                .arg(isYt ? "遥调" : "遥控").arg(ioa).arg(desc));
        }
    }
}

void Simu104Controller::onYkPreset() { sendControl(true, false); }
void Simu104Controller::onYkExecute()   { sendControl(false, false); }
void Simu104Controller::onYtPreset() { sendControl(true, true); }
void Simu104Controller::onYtExecute()   { sendControl(false, true); }
void Simu104Controller::onYkCancel() { sendCancel(false); }
void Simu104Controller::onYtCancel() { sendCancel(true); }

// 遥控/遥调 撤销：预置/执行在途时抢占取消（COT=撤销）
void Simu104Controller::sendCancel(bool yt)
{
    const QString kind = yt ? "遥调" : "遥控";
    if (!m_client || !m_client->isConnected()) {
        QMessageBox::information(m_window, kind, "请先建立104连接");
        return;
    }
    // 从下拉框取 IOA（与 sendControl 一致）：文本未改动时用选中项 data；
    // 手动改动过文本框则以输入框为准，避免旧选中项覆盖手输值
    QComboBox *ioaCmb = yt ? m_view.cmb_simu104_yt_ioa : m_view.cmb_simu104_yk_ioa;
    const QString text = ioaCmb->currentText().trimmed();
    const int selIdx = ioaCmb->currentIndex();
    const bool fromCombo = selIdx >= 0
        && ioaCmb->itemText(selIdx) == text
        && ioaCmb->itemData(selIdx).canConvert<int>();
    bool ok = fromCombo;
    int ioa = fromCombo ? ioaCmb->itemData(selIdx).toInt() : 0;
    if (!fromCombo)
        ioa = text.toInt(&ok);
    if (!ok || ioa <= 0) {
        QMessageBox::warning(m_window, kind,
            QString("请选择%1点，或直接输入 IOA（1-16777215）").arg(kind));
        return;
    }
    // 与发送路径一致：勾选南瑞偏移时按段内点号叠加（含双重偏移确认），
    // 保证撤销 IOA 与在途命令一致
    const QCheckBox *offsetChk = yt ? m_view.chk_simu104_yt_offset : m_view.chk_simu104_yk_offset;
    if (offsetChk && offsetChk->isChecked()) {
        if (!confirmOffsetIfNeeded(ioa, fromCombo, kind))
            return;
        ioa += 0x6000;
    }
    if (!requireLoginReauth(kind + QStringLiteral("撤销"), ioa)) {
        appendEvent(QString("%1撤销已取消（未通过二次认证）IOA=%2").arg(kind).arg(ioa));
        return;
    }

    const quint8 type = yt
        ? PowerComm::Iec104::toValue(PowerComm::Iec104::TypeId::ShortFloatSetpoint)
        : PowerComm::Iec104::toValue(PowerComm::Iec104::TypeId::SingleCommand);
    const bool sent = m_client->sendRemoteCancel(static_cast<quint32>(ioa), type);
    appendEvent(QString("%1撤销 IOA=%2 %3").arg(kind).arg(ioa).arg(sent ? "已发送" : "未发出"));
    if (!sent) {
        QMessageBox::warning(m_window, kind,
            QString("撤销未发出（无在途%1命令或通道繁忙）。").arg(kind));
        return;
    }
    m_lastCmdIoa = static_cast<quint32>(ioa);
    m_lastCmdIsYt = yt;
    m_lastCmdIsPreset = false;
    m_lastCmdIsCancel = true;
}

void Simu104Controller::onTableDoubleClicked(const QModelIndex &index)
{
    int row = m_proxy->mapToSource(index).row();
    if (row < 0 || row >= m_model->pointCount())
        return;
    const auto &pt = m_model->pointAt(row);

    // 遥控/遥调点：双击自动选中下拉框中对应点（便于人工遥控/遥调，无需连接即可查点）
    auto selectByIoa = [](QComboBox *cb, int ioa) {
        if (!cb) return;
        for (int i = 0; i < cb->count(); ++i) {
            if (cb->itemData(i).toInt() == ioa) {
                cb->setCurrentIndex(i);
                return;
            }
        }
    };
    if (pt.pointType == PointType::YK) {
        selectByIoa(m_view.cmb_simu104_yk_ioa, pt.ioa);
        appendEvent(QString("已选择遥控 IOA=%1（%2）").arg(pt.ioa).arg(pt.rcdName));
        return;
    }
    if (pt.pointType == PointType::YT) {
        selectByIoa(m_view.cmb_simu104_yt_ioa, pt.ioa);
        appendEvent(QString("已选择遥调 IOA=%1（%2）").arg(pt.ioa).arg(pt.rcdName));
        return;
    }

    if (!m_client || !m_client->isConnected()) {
        QMessageBox::information(m_window, "104模拟",
            QString::fromUtf8("请先在状态栏点击「连接」，建立104通信后再双击发送数据。"));
        return;
    }

    if (pt.pointType == PointType::YX) {
        // 遥信
        bool on = false;
        if (Simu104SendDialog::sendYX(m_window, pt.ioa, on)) {
            m_client->sendYX(pt.ioa, on);
            m_model->updateYXValue(pt.ioa, on);
        }
    } else if (pt.pointType == PointType::YC) {
        // 遥测
        float value = 0.0f;
        if (Simu104SendDialog::sendYC(m_window, pt.ioa, value)) {
            m_client->sendYC(pt.ioa, value);
            m_model->updateYCValue(pt.ioa, value);
        }
    }
}

// 右键菜单：人工确认工作流（已完成/未完成/清除）
void Simu104Controller::onTableContextMenu(const QPoint &pos)
{
    const QModelIndex idx = m_view.tbv_simu104->indexAt(pos);
    if (!idx.isValid())
        return;
    const int sourceRow = m_proxy->mapToSource(idx).row();
    if (sourceRow < 0 || sourceRow >= m_model->pointCount())
        return;

    const auto &pt = m_model->pointAt(sourceRow);
    QMenu menu(m_window);
    QAction *actPass  = menu.addAction(QString("确认通过（已完成）：%1").arg(pt.rcdName));
    QAction *actFail  = menu.addAction("确认未通过（未完成）");
    QAction *actClear = menu.addAction("清除确认");
    QAction *chosen = menu.exec(m_view.tbv_simu104->viewport()->mapToGlobal(pos));
    if (chosen == actPass)
        confirmRow(sourceRow, true);
    else if (chosen == actFail)
        confirmRow(sourceRow, false);
    else if (chosen == actClear)
        clearManualResult(sourceRow);
}

void Simu104Controller::confirmRow(int sourceRow, bool pass)
{
    const auto &pt = m_model->pointAt(sourceRow);
    m_model->setManualResult(sourceRow, pass ? "已完成" : "未完成");
    writeManualResultToDb(pt.ioa, pass ? "PASS" : "FAIL", pt.currentValue,
                          pt.pointType, pt.mappingId);
    appendEvent(QString("人工确认 IOA=%1 %2").arg(pt.ioa).arg(pass ? "已完成" : "未完成"));
}

void Simu104Controller::clearManualResult(int sourceRow)
{
    const auto &pt = m_model->pointAt(sourceRow);
    m_model->setManualResult(sourceRow, QString());

    const int projectId = DBManager::instance().isProjectOpen()
                          ? DBManager::instance().currentProjectId() : 0;
    if (projectId > 0) {
        // RCD 行身份由 mappingId 决定，避免重复 IOA 误清其它 RCD 行。
        if (pt.mappingId > 0)
            DBManager::instance().updateMappingCheckStatus(pt.mappingId, "UNTESTED");
    }
    appendEvent(QString("清除人工确认 IOA=%1").arg(pt.ioa));
}

// 按 RCD 换算 IOA 查找聚合映射并写回测试结果，供验收报告使用。
void Simu104Controller::writeManualResultToDb(int ioa, const QString &status,
                                              const QString &recv, int pointType,
                                              int mappingId)
{
    const int projectId = DBManager::instance().isProjectOpen()
                          ? DBManager::instance().currentProjectId() : 0;
    if (projectId <= 0)
        return;

    if (mappingId > 0) {
        DBManager::instance().updateMappingTestResult(
            mappingId, status, QString(), recv, 0.0);
        return;
    }

    const auto mappings = DBManager::instance().loadPointMappings(projectId);
    for (const auto &m : mappings) {
        // 按 (RCD 类型, RCD 换算 IOA) 匹配；跨类型同号必须相互隔离。
        // 无行上下文的遥控/遥调确认按 RCD 换算地址定位，不读取主站 IOA。
        if (normalize104Ioa(m.rcdPointType, m.rcdPointNo) == ioa
                && m.rcdPointType == pointType && m.id > 0) {
            // 人工确认无"发送值"，仅记录接收值与测试时间
            DBManager::instance().updateMappingTestResult(m.id, status, QString(), recv, 0.0);
        }
    }
}

// 南瑞段偏移双重偏移确认：勾选 +0x6000 时，若 IOA 来自点表选择或已 ≥0x6000，
// 提示可能已含段偏移，避免叠加后发出错误地址
bool Simu104Controller::confirmOffsetIfNeeded(int ioa, bool fromCombo,
                                              const QString &kind) const
{
    if (ioa < 0x6000 && !fromCombo)
        return true;
    const auto ans = QMessageBox::warning(m_window, kind,
        QString("已勾选南瑞段偏移(+0x6000)，当前 IOA=%1%2。\n"
                "若该值已含 0x6000 段偏移，将发送错误地址 0x%3。\n"
                "确认继续？")
            .arg(ioa)
            .arg(fromCombo ? QString("（来自点表选择）") : QString("（手动输入）"))
            .arg(ioa + 0x6000, 0, 16),
        QMessageBox::Ok | QMessageBox::Cancel);
    return ans == QMessageBox::Ok;
}

// 遥控/遥调二次认证：绑定当前登录身份；60 秒内复用认证但每次操作均留审计。
bool Simu104Controller::requireLoginReauth(const QString &operation, int ioa)
{
#if !POINTMATCH_ENABLE_TEST_SECURITY
    Q_UNUSED(operation);
    Q_UNUSED(ioa);
    return DBManager::instance().canCurrentUser(DBManager::UserPermission::Operate);
#else
    auto &database = DBManager::instance();
    const QString target = QStringLiteral("IEC104 IOA=%1").arg(ioa);
    if (!database.canCurrentUser(DBManager::UserPermission::Operate)) {
        database.recordSecurityAudit(QStringLiteral("CONTROL_REAUTH_104"), target,
                                     operation, QStringLiteral("DENIED_ROLE"));
        QMessageBox::warning(m_window, QStringLiteral("权限不足"),
                             QStringLiteral("当前账号不能执行%1。").arg(operation));
        return false;
    }
    if (m_lastReauthTime.isValid()
        && m_lastReauthTime.secsTo(QDateTime::currentDateTime()) < 60) {
        database.recordSecurityAudit(QStringLiteral("CONTROL_REAUTH_104"), target,
                                     operation, QStringLiteral("AUTHORIZED_CACHED"));
        return true;
    }

    bool ok = false;
    const QString password = QInputDialog::getText(
        m_window, QStringLiteral("104控制操作身份复核"),
        QStringLiteral("操作：%1\n用户：%2\n请输入当前用户密码：")
            .arg(operation, database.currentUsername()),
        QLineEdit::Password, QString(), &ok);
    if (!ok) {
        database.recordSecurityAudit(QStringLiteral("CONTROL_REAUTH_104"), target,
                                     operation, QStringLiteral("CANCELLED"));
        return false;
    }
    if (!database.reauthenticateCurrentUser(password)) {
        database.recordSecurityAudit(QStringLiteral("CONTROL_REAUTH_104"), target,
                                     operation, QStringLiteral("DENIED_PASSWORD"));
        QMessageBox::warning(m_window, QStringLiteral("身份复核失败"),
                             QStringLiteral("密码错误，控制操作已阻止。"));
        return false;
    }

    m_lastReauthTime = QDateTime::currentDateTime();
    database.recordSecurityAudit(QStringLiteral("CONTROL_REAUTH_104"), target,
                                 operation, QStringLiteral("AUTHORIZED"));
    return true;
#endif
}

void Simu104Controller::onClientEvent(const QString &event)
{
    if (sender() && sender() != m_client) return;
    // 页面只保留统一的总召开始/结束，过滤协议层的近义过程事件。
    if (shouldSuppressSimu104ProtocolEvent(event))
        return;
    appendEvent(event);
}

void Simu104Controller::onClientStateChanged(Iec104Client::ConnState state)
{
    if (sender()) {
        for (int i = 0; i < 4; ++i) {
            if (sender() == m_clients[i]) {
                m_channelStates[i] = state;
                emit channelStateChanged(i, state);
                break;
            }
        }
        if (m_view.btn_simu104_connect)
            m_view.btn_simu104_connect->setEnabled(!anyChannelActive());
        if (m_view.btn_simu104_disconnect)
            m_view.btn_simu104_disconnect->setEnabled(anyChannelActive());
        if (sender() != m_client) return;
    }

    // 通道配置页与对点工作页共享同一条真实 104 链路状态。
    emit clientStateChanged(state);
    if (!m_view.lbl_simu104_connstatus) return;

    switch (state) {
    case Iec104Client::Connected:
        m_view.lbl_simu104_connstatus->setText("● 已连接");
        m_view.lbl_simu104_connstatus->setStyleSheet("color: green; font-weight: bold;");
        break;
    case Iec104Client::Connecting:
        m_view.lbl_simu104_connstatus->setText("● 连接中...");
        m_view.lbl_simu104_connstatus->setStyleSheet("color: orange; font-weight: bold;");
        break;
    case Iec104Client::Disconnected:
        m_view.lbl_simu104_connstatus->setText("● 已断开");
        m_view.lbl_simu104_connstatus->setStyleSheet("color: red; font-weight: bold;");
        // 连接断开后清除未完成的预置状态
        m_pendingYkIoa = -1;
        m_pendingYtIoa = -1;
        m_pendingYtValue = 0.0f;
        // 清除 UI 命令上下文，避免重连后陈旧状态误配新命令的确认回调
        m_lastCmdIoa = 0;
        m_lastCmdIsYt = false;
        m_lastCmdIsPreset = false;
        m_lastCmdIsCancel = false;
        m_giInProgress = false;
        break;
    }

    // 连接按钮随状态联动，避免重复点击
    const bool connected  = (state == Iec104Client::Connected);
    if (m_view.btn_simu104_connect)    m_view.btn_simu104_connect->setEnabled(!anyChannelActive());
    if (m_view.btn_simu104_disconnect) m_view.btn_simu104_disconnect->setEnabled(anyChannelActive());
    if (m_view.btn_simu104_reconnect)  m_view.btn_simu104_reconnect->setEnabled(connected);

    // 操作按钮（总召/时钟同步/测试帧/链路复位/遥控/遥调）仅连接后可用
    const QList<QPushButton *> opButtons = {
        m_view.btn_simu104_gi, m_view.btn_simu104_timesync, m_view.btn_simu104_testframe,
        m_view.btn_simu104_reset, m_view.btn_simu104_yk_preset, m_view.btn_simu104_yk_exec,
        m_view.btn_simu104_yk_cancel, m_view.btn_simu104_yt_preset, m_view.btn_simu104_yt_exec,
        m_view.btn_simu104_yt_cancel
    };
    for (auto *btn : opButtons)
        if (btn) btn->setEnabled(connected);
}

void Simu104Controller::onYXReceived(quint32 ioa, bool value, quint8 quality,
                                     const QDateTime &ts)
{
    if (sender() && sender() != m_client) return;
    const int pointIoa = static_cast<int>(ioa);
    m_model->updateYXValue(pointIoa, value, quality, ts);
    if (shouldDisplaySimu104ReceivedData(m_giInProgress)) {
        const int row = m_model->findRowByIOA(pointIoa, PointType::YX);
        const Simu104Point &point = m_model->pointAt(row);
        appendEvent(QStringLiteral("收到遥信：点号=%1，名称=%2，值=%3，品质=%4")
            .arg(pointIoa)
            .arg(point.rcdName.isEmpty() ? QStringLiteral("—") : point.rcdName)
            .arg(value ? QStringLiteral("合") : QStringLiteral("分"))
            .arg(point.quality.isEmpty() ? QString::number(quality) : point.quality));
        selectPointRow(pointIoa, PointType::YX);
    }
    emit yxReceived(ioa, value, quality, ts);   // 转发给对点引擎
}

void Simu104Controller::onYCReceived(quint32 ioa, float value, quint8 quality,
                                     const QDateTime &ts)
{
    if (sender() && sender() != m_client) return;
    const int pointIoa = static_cast<int>(ioa);
    m_model->updateYCValue(pointIoa, value, quality, ts);
    if (shouldDisplaySimu104ReceivedData(m_giInProgress)) {
        const int row = m_model->findRowByIOA(pointIoa, PointType::YC);
        const Simu104Point &point = m_model->pointAt(row);
        appendEvent(QStringLiteral("收到遥测：点号=%1，名称=%2，值=%3，品质=%4")
            .arg(pointIoa)
            .arg(point.rcdName.isEmpty() ? QStringLiteral("—") : point.rcdName)
            .arg(value, 0, 'f', 3)
            .arg(point.quality.isEmpty() ? QString::number(quality) : point.quality));
        selectPointRow(pointIoa, PointType::YC);
    }
    emit ycReceived(ioa, value, quality, ts);   // 转发给对点引擎
}

void Simu104Controller::selectPointRow(int ioa, int pointType)
{
    if (!m_model || !m_proxy || !m_view.tbv_simu104) return;
    const int sourceRow = m_model->findRowByIOA(ioa, pointType);
    if (sourceRow < 0) return;

    QModelIndex proxyIndex = m_proxy->mapFromSource(
        m_model->index(sourceRow, Simu104Model::ColIOA));
    if (!proxyIndex.isValid()) {
        // 收到的业务数据优先可见：清除筛选后重新定位该点。
        m_view.le_simu104_search->clear();
        m_view.cmb_simu104_type->setCurrentIndex(0);
        m_view.cmb_simu104_ied->setCurrentIndex(0);
        onFilterChanged();
        proxyIndex = m_proxy->mapFromSource(
            m_model->index(sourceRow, Simu104Model::ColIOA));
    }
    if (!proxyIndex.isValid()) return;

    m_view.tbv_simu104->selectionModel()->select(
        proxyIndex, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    m_view.tbv_simu104->setCurrentIndex(proxyIndex);
    m_view.tbv_simu104->scrollTo(proxyIndex, QAbstractItemView::PositionAtCenter);
}

void Simu104Controller::onFilterChanged()
{
    if (!m_proxy) return;

    // 搜索文本
    m_proxy->setSearchText(m_view.le_simu104_search->text());

    // 类型筛选（"全部" → Unknown，其余由中文名映射为 PointType 编号）
    QString typeText = m_view.cmb_simu104_type->currentText();
    int typeFilter = pointTypeFromName(typeText);
    m_proxy->setTypeFilter(typeFilter);

    // IED 筛选
    m_proxy->setIEDFilter(m_view.cmb_simu104_ied->currentText());
}
int Simu104Controller::asduAddress() const
{
    return m_client ? static_cast<int>(m_client->asduAddr()) : 0;
}
