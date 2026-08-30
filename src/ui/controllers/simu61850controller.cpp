#include "simu61850controller.h"
#include "core/iec61850receiverconfig.h"
#include "ui/dialogs/iec61850simuhelper.h"
#include "./ui_mainwindow.h"
#include "mainwindow.h"
#include "dbmanager.h"
#include "core/iec61850dualnetworkpolicy.h"
#include "core/iec61850clientreadinesspolicy.h"
#include "ui/simuuihelper.h"
#include "./include/networkhelper.h"
#include "models/simu61850model.h"
#include "models/simu61850filterproxy.h"
#include "filterheaderview.h"
#include "include/dataparsers.h"
#include <powercomm/iec61850/gse/gooseengine.h>
#include <powercomm/iec61850/gse/goosebuilder.h>
#include "logging/logcategories.h"

#include <QMessageBox>
#include <QInputDialog>
#include <QHeaderView>
#include <QComboBox>
#include <QLineEdit>
#include <QPushButton>
#include <QTreeView>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QStandardItemModel>
#include <QStandardItem>
#include <QBrush>
#include <QTimer>
#include <QRandomGenerator>
#include <QtMath>
#include <QFileInfo>
#include <QItemSelectionModel>
#include <QIntValidator>
#include <QDoubleValidator>
#include <QThread>
#include <QPointer>
#include <QHash>

using PowerComm::Iec61850::Goose::GooseEngine;
using PowerComm::Iec61850::Goose::GoosePdu;
using PowerComm::Iec61850::Goose::buildGooseChannels;

#include <QDialog>
#include <QProgressBar>
#include <QElapsedTimer>
#include <QVBoxLayout>
#include <QLabel>
#include <QEvent>
#include <QSplitter>

namespace {

// SISCO MMS/P61850 内部含 MMSServer::m_instance 等进程级全局状态；同时构造
// 两个 Ported61850Server 会重复初始化其堆内存。这里只允许当前进程有一个所有者。
QPointer<Simu61850Controller> g_61850ServerOwner;

Simu61850View mainWindow61850View(Ui::MainWindow *ui)
{
    Simu61850View view;
    if (!ui)
        return view;
    view.start = ui->btn_61850_start;
    view.stop = ui->btn_61850_stop;
    view.query = ui->btn_61850_query;
    view.refresh = ui->btn_61850_refresh;
    view.resetAll = ui->btn_61850_reset_all;
    view.resetYx = ui->btn_61850_reset_yx;
    view.sendAll = ui->btn_61850_send_all;
    view.autoStart = ui->btn_61850_auto_start;
    view.autoStop = ui->btn_61850_auto_stop;
    view.iedFilter = ui->cmb_61850_ied;
    view.typeFilter = ui->cmb_61850_type;
    view.fcFilter = ui->cmb_61850_fc;
    view.stats = ui->lbl_61850_stats;
    view.status = ui->lbl_61850_status;
    view.localIp = ui->lbl_simu61850_ip;
    view.iedSearch = ui->le_61850_ied_search;
    view.search = ui->le_61850_search;
    view.period = ui->le_61850_period;
    view.step = ui->le_61850_step;
    view.minimum = ui->le_61850_min;
    view.maximum = ui->le_61850_max;
    view.events = ui->lw_61850_events;
    view.frames = ui->lw_61850_frames;
    view.periodic = ui->rb_61850_periodic;
    view.random = ui->rb_61850_random;
    view.sine = ui->rb_61850_sine;
    view.mainSplitter = ui->spl_61850_main;
    view.bottomSplitter = ui->spl_61850_bottom;
    view.points = ui->tbv_61850;
    view.iedTree = ui->tv_61850_ied;
    view.clientSessions = ui->tbw_61850_clients;
    return view;
}

QString validateServiceBindings(
    const QVector<PowerComm::Iec61850::IedNetworkBinding> &bindings,
    bool dualNetworkEnabled)
{
    QVector<Iec61850ServiceEndpoint> endpoints;
    endpoints.reserve(bindings.size());
    for (const auto &binding : bindings)
        endpoints.append({binding.iedName, binding.serviceIp, binding.networkLeg});
    return Iec61850DualNetworkPolicy::validateBindings(endpoints, dualNetworkEnabled);
}

} // namespace

bool Simu61850View::isComplete() const
{
    return start && stop && query && refresh && resetAll && resetYx && sendAll
        && autoStart && autoStop && iedFilter && typeFilter && fcFilter && stats
        && status && iedSearch && search && period && step
        && minimum && maximum && events && frames && periodic && random && sine
        && mainSplitter && bottomSplitter && points && iedTree;
}

Simu61850Controller::Simu61850Controller(Ui::MainWindow *ui, MainWindow *window)
    : Simu61850Controller(mainWindow61850View(ui), window, Mode::Project)
{
}

Simu61850Controller::Simu61850Controller(const Simu61850View &view, QWidget *window,
                                         Mode mode)
    : QObject(window)
    , m_view(view)
    , m_window(window)
    , m_mode(mode)
{
    // 所有模式都以目标 IED 的任一已启用 Report 的 Association 作为转发前提；
    // 工程配置中的源 IP 仅用于在界面中标识远动机和监控后台角色。
}

Simu61850Controller::~Simu61850Controller()
{
    // 超时后宁可将对象保留到进程结束，也不能从错误线程强制析构协议对象。
    if (m_server && !shutdownAndWait())
        (void)m_server.release();
    if (g_61850ServerOwner == this)
        g_61850ServerOwner.clear();
}

bool Simu61850Controller::eventFilter(QObject *obj, QEvent *ev)
{
    // 窗口首次 Show 后应用拆分器默认宽度（IED 树 240px）
    if (obj == m_window && ev->type() == QEvent::Show && !m_61850SplitterApplied)
        apply61850SplitterDefault();
    return QObject::eventFilter(obj, ev);
}

void Simu61850Controller::apply61850SplitterDefault()
{
    QSplitter *sp = m_view.mainSplitter;
    if (!sp) {
        m_61850SplitterApplied = true;
        return;
    }
    m_61850SplitterApplied = true;
    if (m_window)
        m_window->removeEventFilter(this);
    // 左 0 / 右 1：之后窗口缩放只伸缩右侧点表区，IED 树保持 280px。
    // 注意：不能因宽度未就绪就 zero-delay 自旋重试——程序启动时 61850 页
    // 处于隐藏状态（stk_main 停在 step1），隐藏控件宽度恒为 0，自旋会以
    // 100% CPU 刷爆事件循环，导致全局卡顿（设置页面/启动进度条全部受累）。
    // QSplitter 的尺寸会被记住，页面显示后按此值布局即可。
    sp->setStretchFactor(0, 0);
    sp->setStretchFactor(1, 1);
    const int rightW = sp->width() > 0 ? qMax(sp->width() - 280, 400) : 800;
    sp->setSizes({280, rightW});

}

void Simu61850Controller::init()
{
    Q_ASSERT_X(m_view.isComplete(), "Simu61850Controller::init",
               "61850 simulator view binding is incomplete");
    // 拆分器初始宽度：IED 树默认 280px，剩余空间归右侧点表区。
    // .ui 的 sizes 属性不被 uic 支持（sizelist/stringlist 均不可用），
    // 且 init() 在窗口 show 前执行、此时宽度不可靠，故在窗口首个 Show 事件后设置
    if (m_view.mainSplitter)
        m_window->installEventFilter(this);

    // ===== IEC61850 Server =====
    // 服务器必须无父对象创建：带父对象的 QObject 无法 moveToThread（Qt 规定），
    // 否则工作线程迁移静默失效，排队的 doStartServer 会在主线程事件循环内执行，
    // 大 SCD 的 LoadSCD 直接卡死 UI（模态进度条冻结）。
    // 生命周期由控制器独占；退出前先同步关停协议线程，再由 unique_ptr 释放。
    // 不在页面初始化时创建协议服务。主页面 Controller 常驻；若独立工具再创建
    // 第二个实例，会重复初始化底层全局 MMS 堆并导致 0xc0000374。服务统一在
    // 用户点击“启动”时由 ensureServer() 按需创建。
    // ===== 61850 点表 Model + Proxy =====
    m_model = new Simu61850Model(this);
    m_proxy = new Simu61850FilterProxy(this);
    m_proxy->setSourceModel(m_model);

    // 数据变化 → 触发 Report
    connect(m_model, &Simu61850Model::pointChanged,
            this, &Simu61850Controller::onPointChanged);

    // ===== IED 模型创建并绑定到 UI 中的 QTreeView =====
    m_iedModel = new QStandardItemModel(m_view.iedTree);
    m_iedModel->setHorizontalHeaderLabels({"IED名称", "状态"});
    m_view.iedTree->setModel(m_iedModel);
    m_view.iedTree->setHeaderHidden(true);

    // ===== 点表模型绑定 =====
    m_view.points->setModel(m_proxy);
    // 表头过滤行：先替换表头，再应用列宽策略；逐列输入即时过滤；
    // 右键菜单含隐藏/显示列、复制列名，替代原 setupTableHeaderContextMenu
    auto *filterHeader = new FilterHeaderView(Qt::Horizontal, m_view.points);
    m_view.points->setHorizontalHeader(filterHeader);
    connect(filterHeader, &FilterHeaderView::filterTextChanged,
            m_proxy, &ColumnFilterProxyModel::setColumnFilter);
    // 装置模拟点表只需要逐列过滤；关闭排序及排序指示，避免批量模型更新时行持续重排。
    filterHeader->setSortIndicatorShown(false);
    m_view.points->setSortingEnabled(false);
    // 显示行号（垂直表头）：随过滤自动更新，末尾行号即当前可见行数
    m_view.points->verticalHeader()->setVisible(true);
    m_view.points->verticalHeader()->setDefaultSectionSize(24);
    m_view.points->verticalHeader()->setMinimumWidth(30);
    m_view.points->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    // 各列均按内容或用户拖动后的宽度显示；末列不自动拉伸，避免刷新自适应时
    // “更新时间”列将填充宽度当作内容宽度而持续增长。
    m_view.points->horizontalHeader()->setStretchLastSection(false);
    m_view.points->setColumnWidth(Simu61850Model::ColName, 120);
    m_view.points->setColumnWidth(Simu61850Model::ColIED, 80);
    m_view.points->setColumnWidth(Simu61850Model::ColLN, 70);
    m_view.points->setColumnWidth(Simu61850Model::ColFC, 40);
    m_view.points->setColumnWidth(Simu61850Model::ColRef, 180);
    m_view.points->setColumnWidth(Simu61850Model::ColType, 50);
    m_view.points->setColumnWidth(Simu61850Model::ColValue, 70);
    m_view.points->setColumnWidth(Simu61850Model::ColSimValue, 70);
    m_view.points->setColumnWidth(Simu61850Model::ColQuality, 50);

    // 过滤下拉初始项
    m_view.iedFilter->addItem("全部");
    m_view.typeFilter->addItems({"全部", "遥信", "遥测", "遥控", "遥调"});
    m_view.fcFilter->addItem("全部");

    // Splitter 拉伸比与初始大小
    m_view.mainSplitter->setStretchFactor(0, 1);
    m_view.mainSplitter->setStretchFactor(1, 3);
    m_view.mainSplitter->setSizes(QList<int>() << 2200 << 6000);
    m_view.bottomSplitter->setStretchFactor(0, 1);
    m_view.bottomSplitter->setStretchFactor(1, 2);
    m_view.bottomSplitter->setSizes(QList<int>() << 4000 << 6000);

    if (m_view.clientSessions) {
        m_view.clientSessions->setColumnCount(8);
        m_view.clientSessions->setHorizontalHeaderLabels(
            {QStringLiteral("角色"), QStringLiteral("Association"),
             QStringLiteral("远端IP"), QStringLiteral("IED/网"),
             QStringLiteral("通信"), QStringLiteral("RptEna / RCB"),
             QStringLiteral("报告提交"), QStringLiteral("最后报告")});
        m_view.clientSessions->setEditTriggers(QAbstractItemView::NoEditTriggers);
        m_view.clientSessions->setSelectionBehavior(QAbstractItemView::SelectRows);
        m_view.clientSessions->setAlternatingRowColors(true);
        m_view.clientSessions->horizontalHeader()->setStretchLastSection(true);
        m_view.clientSessions->verticalHeader()->setVisible(false);
    }
    m_clientSessionRefreshTimer = new QTimer(this);
    m_clientSessionRefreshTimer->setSingleShot(true);
    connect(m_clientSessionRefreshTimer, &QTimer::timeout, this, [this]() {
        updateClientSessionTable();
        updateStatsBar();
        if (m_pendingReportControlEnabledCount == 0
            && m_pendingReportControlDisabledCount == 0) {
            return;
        }

        // Client 建连会连续上报许多 RCB 状态，逐条写 QListWidget 并滚动会阻塞 UI。
        appendEvent(QStringLiteral("RptEna 状态已更新：启用 %1 条，关闭 %2 条")
                        .arg(m_pendingReportControlEnabledCount)
                        .arg(m_pendingReportControlDisabledCount));
        m_pendingReportControlEnabledCount = 0;
        m_pendingReportControlDisabledCount = 0;
        emit clientSessionStateChanged();
    });

    // 模拟值编辑统一走双击/右键对话框：禁用 view 行内编辑（NoEditTriggers），
    // 避免双击"模拟值"列时行内编辑器与赋值对话框同时出现
    m_view.points->setEditTriggers(QAbstractItemView::NoEditTriggers);

    // 自动模拟参数输入校验
    QIntValidator *periodValidator = new QIntValidator(1, 60000, this);
    m_view.period->setValidator(periodValidator);
    QDoubleValidator *dblValidator = new QDoubleValidator(-1e9, 1e9, 4, this);
    m_view.step->setValidator(dblValidator);
    m_view.minimum->setValidator(dblValidator);
    m_view.maximum->setValidator(dblValidator);

    // ===== 信号连接 =====
    if (m_view.start == m_view.stop) {
        // 独立工具用一个按钮承载启停；主页面仍保留两个独立按钮。
        connect(m_view.start, &QPushButton::clicked, this, [this]() {
            const bool active = m_server &&
                m_server->state() != Ported61850Server::Stopped;
            if (active) {
                onStop();
                return;
            }
            if (m_standaloneStartHandler) {
                m_standaloneStartHandler();
                return;
            }
            onStart();
        });
    } else {
        connect(m_view.start, &QPushButton::clicked, this, &Simu61850Controller::onStart);
        connect(m_view.stop, &QPushButton::clicked, this, &Simu61850Controller::onStop);
    }
    connect(m_view.points, &QTableView::doubleClicked, this, &Simu61850Controller::onTableDoubleClicked);
    connect(m_view.query, &QPushButton::clicked, this, &Simu61850Controller::onFilterChanged);
    connect(m_view.refresh, &QPushButton::clicked, this, [this]() {
        refreshIpLabels();
        reloadFromDB();
    });

    // 服务错误信号

    // 事件日志右键菜单（参照 104 通信事件）
    setupEventListContextMenu(m_view.events);
    setupEventListContextMenu(m_view.frames);
    connect(m_view.iedTree, &QTreeView::clicked, this, &Simu61850Controller::onIedClicked);

    // 过滤栏信号
    connect(m_view.iedFilter, QOverload<const QString &>::of(&QComboBox::currentTextChanged),
            this, &Simu61850Controller::onFilterChanged);
    connect(m_view.typeFilter, QOverload<const QString &>::of(&QComboBox::currentTextChanged),
            this, &Simu61850Controller::onFilterChanged);
    connect(m_view.fcFilter, QOverload<const QString &>::of(&QComboBox::currentTextChanged),
            this, &Simu61850Controller::onFilterChanged);
    connect(m_view.search, &QLineEdit::textChanged, this, &Simu61850Controller::onFilterChanged);
    connect(m_view.iedSearch, &QLineEdit::textChanged, this, [this](const QString &text) {
        if (!m_iedModel) return;
        for (int i = 0; i < m_iedModel->rowCount(); ++i) {
            auto *item = m_iedModel->item(i);
            m_view.iedTree->setRowHidden(i, QModelIndex(), !text.isEmpty() &&
                !item->text().toLower().contains(text.toLower()));
        }
    });

    // 表格右键菜单
    m_view.points->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_view.points, &QTableView::customContextMenuRequested,
            this, &Simu61850Controller::onTableContextMenu);

    // 批量操作
    connect(m_view.resetYx, &QPushButton::clicked, this, &Simu61850Controller::onResetAllYX);
    connect(m_view.resetAll, &QPushButton::clicked, this, &Simu61850Controller::onResetAllValues);
    connect(m_view.sendAll, &QPushButton::clicked, this, [this]() {
        if (!m_model || !m_server || !m_server->isRunning()) {
            QMessageBox::information(m_window, "全部发送", "请先启动61850服务！");
            return;
        }
        // 无客户端且 GOOSE 未运行时，全部发送无接收方
        if (!hasActiveReceiver()) {
            QMessageBox::information(m_window, "全部发送",
                "暂无客户端连接（GOOSE 未运行），发送无接收方！");
            return;
        }
        // MMS 模式只发送已连接 IED 的点；GOOSE 运行时允许广播数据集变位。
        int operable = 0;
        for (int i = 0; i < m_model->pointCount(); ++i)
            if (isPointOperable(i))
                ++operable;
        if (operable == 0) {
            QMessageBox::information(m_window, "全部发送", "没有可发送的点。");
            return;
        }
        if (QMessageBox::question(m_window, "全部发送",
                QString("确定发送 %1 个可操作点的当前值吗？").arg(operable),
                QMessageBox::Yes | QMessageBox::No) != QMessageBox::Yes)
            return;
        int sent = 0;
        for (int i = 0; i < m_model->pointCount(); ++i) {
            const auto &pt = m_model->pointAt(i);
            if (!isPointOperable(i)) continue;
            m_server->updateData(pt.iedName, pt.reference, pt.currentValue, pt.quality);
            // “全部发送”没有经过 Model::pointChanged，GOOSE DataSet 点必须
            // 显式投递给引擎，否则仅 GOOSE 模式下按钮看似成功却不会发包。
            if (m_gooseRunning && m_goose && isGoosePoint(pt.reference)) {
                QMetaObject::invokeMethod(m_goose, "onPointChanged", Qt::QueuedConnection,
                                          Q_ARG(QString, pt.iedName),
                                          Q_ARG(QString, pt.reference),
                                          Q_ARG(QVariant, pt.currentValue),
                                          Q_ARG(quint8, pt.quality));
            }
            ++sent;
        }
        appendEvent(QString("全部发送（%1 点）").arg(sent));
    });

    // ===== 自动模拟定时器 =====
    m_autoTimer = new QTimer(this);
    m_autoTimer->setInterval(1000);
    connect(m_autoTimer, &QTimer::timeout, this, &Simu61850Controller::onAutoTick);
    connect(m_view.autoStart, &QPushButton::clicked, this, &Simu61850Controller::onAutoStart);
    connect(m_view.autoStop, &QPushButton::clicked, this, &Simu61850Controller::onAutoStop);

    // ===== 刷新 61850 IP 标签 =====
    refreshIpLabels();
    updateClientSessionTable();

    // 初始化操作按钮可用状态（服务初始为停止）
    onServerStateChanged(Ported61850Server::Stopped);
}

bool Simu61850Controller::ensureServer()
{
    if (m_server)
        return true;
    if (g_61850ServerOwner && g_61850ServerOwner != this) {
        QMessageBox::warning(m_window, QStringLiteral("61850服务"),
            QStringLiteral("另一个 61850 装置模拟页面正在使用协议服务，请先停止该页面的服务。"));
        return false;
    }

    // Ported61850Server 构造时会初始化底层全局 MMS 状态，所以必须先取得唯一所有权。
    g_61850ServerOwner = this;
    m_server = std::make_unique<Ported61850Server>(nullptr);
    Ported61850Server *server = m_server.get();
    connect(server, &Ported61850Server::stateChanged,
            this, &Simu61850Controller::onServerStateChanged, Qt::QueuedConnection);
    connect(server, &Ported61850Server::associationConnected,
            this, &Simu61850Controller::onAssociationConnected, Qt::QueuedConnection);
    connect(server, &Ported61850Server::associationDisconnected,
            this, &Simu61850Controller::onAssociationDisconnected, Qt::QueuedConnection);
    connect(server, &Ported61850Server::reportControlStateChanged,
            this, &Simu61850Controller::onReportControlStateChanged,
            Qt::QueuedConnection);
    connect(server, &Ported61850Server::reportSubmitted,
            this, &Simu61850Controller::onReportSubmitted, Qt::QueuedConnection);
    connect(server, &Ported61850Server::generalInterrogationStarted,
            this, &Simu61850Controller::onGeneralInterrogationStarted,
            Qt::QueuedConnection);
    connect(server, &Ported61850Server::generalInterrogationFinished,
            this, &Simu61850Controller::onGeneralInterrogationFinished,
            Qt::QueuedConnection);
    connect(server, &Ported61850Server::reportSent,
            this, &Simu61850Controller::onReportSent, Qt::QueuedConnection);
    connect(server, &Ported61850Server::writeRequested,
            this, &Simu61850Controller::onMmsWriteRequested, Qt::QueuedConnection);
    connect(server, &Ported61850Server::eventOccurred,
            this, &Simu61850Controller::appendEvent, Qt::QueuedConnection);
    connect(server, &Ported61850Server::frameSent, this,
            [this](const QByteArray &raw) {
                if (Iec61850Simu::shouldDisplayRawFrame(!m_activeGiReports.isEmpty()))
                    appendFrameToList(m_view.frames, raw, true);
            },
            Qt::QueuedConnection);
    connect(server, &Ported61850Server::frameReceived, this,
            [this](const QByteArray &raw) {
                if (Iec61850Simu::shouldDisplayRawFrame(!m_activeGiReports.isEmpty()))
                    appendFrameToList(m_view.frames, raw, false);
            },
            Qt::QueuedConnection);
    connect(server, &Ported61850Server::errorOccurred, this,
            [this](const PowerComm::Error &error) {
        appendEvent("错误: " + error.message);
        if (m_server && m_server->state() != Ported61850Server::Running)
            m_lastStartError = error.message;
    }, Qt::QueuedConnection);
    if (!m_scdFile.isEmpty())
        server->setScdFile(m_scdFile);
    if (m_externalListenSocket >= 0) {
        server->setExternalListenSocket(m_externalListenSocket);
        m_externalListenSocket = -1; // 所有权已移交给服务实例。
    }
    return true;
}

void Simu61850Controller::releaseServer()
{
    if (!m_server)
        return;
    if (!m_server->shutdownAndWait())
        return;
    m_server.reset();
    m_serverEverStarted = false;
    if (g_61850ServerOwner == this)
        g_61850ServerOwner.clear();
}

void Simu61850Controller::setScdFile(const QString &path)
{
    m_scdFile = path;
    // 同步给 61850 服务器（Ported 后端启动时加载 SCD 到 P6 模型）
    if (m_server)
        m_server->setScdFile(path);
}

void Simu61850Controller::setStandaloneScd(const QString &path,
                                           const QVector<IEDInfo> &ieds)
{
    if (m_mode != Mode::Standalone || !m_model)
        return;
    m_scdFile = path;
    m_standaloneIeds = ieds;
    QVector<PowerComm::Iec61850::IedNetworkBinding> bindings;
    for (const IEDInfo &ied : ieds) {
        for (const AccessPointInfo &accessPoint : ied.accessPoints) {
            if (!accessPoint.ip.trimmed().isEmpty())
                bindings.append({accessPoint.ip.trimmed(), ied.name, QStringLiteral("A")});
            if (!accessPoint.ipB.trimmed().isEmpty())
                bindings.append({accessPoint.ipB.trimmed(), ied.name, QStringLiteral("B")});
        }
    }
    if (m_server) {
        m_server->setScdFile(path);
        m_server->setIedBindings(bindings);
    }
    m_model->loadFromScd(ieds);
    populateIedTree();
    onFilterChanged();
    autoResizeTableColumns();
    updateStatsBar();
}

void Simu61850Controller::setStandaloneEndpoint(const QString &ip, quint16 port)
{
    if (m_mode != Mode::Standalone)
        return;
    m_standaloneIp = ip.trimmed().isEmpty() ? QStringLiteral("0.0.0.0") : ip.trimmed();
    m_standalonePort = port > 0 ? port : 102;
    updateActionButtons();
}

void Simu61850Controller::setStandaloneSelectedIeds(const QStringList &iedNames)
{
    if (m_mode != Mode::Standalone)
        return;
    m_standaloneSelectedIeds = iedNames;
    m_standaloneSelectedIeds.removeDuplicates();
}

void Simu61850Controller::setStandaloneNetworkMode(bool useBNetwork,
                                                   bool dualNetworkEnabled)
{
    if (m_mode != Mode::Standalone)
        return;
    m_standaloneUseBNetwork = useBNetwork;
    m_standaloneDualNetworkEnabled = dualNetworkEnabled;
}

void Simu61850Controller::setStandaloneStartHandler(std::function<void()> handler)
{
    if (m_mode == Mode::Standalone)
        m_standaloneStartHandler = std::move(handler);
}

void Simu61850Controller::setChannelIndex(int index)
{
    m_channelIndex = index;
}

void Simu61850Controller::reloadFromDB()
{
    if (!m_model) return;
    if (m_mode == Mode::Standalone) {
        // Model reset 会使自动模拟保存的源行号失效；与工程模式采用同一清理顺序。
        if (m_autoTimer)
            m_autoTimer->stop();
        m_autoRow = -1;
        m_autoTick = 0;
        updateActionButtons();
        m_model->loadFromScd(m_standaloneIeds);
        populateIedTree();
        onFilterChanged();
        autoResizeTableColumns();
        return;
    }
    int projectId = DBManager::instance().isProjectOpen()
                     ? DBManager::instance().currentProjectId() : 0;
    if (projectId <= 0) return;

    // 重载点表会重建行索引，自动模拟定位失效；先停止并复位，
    // 避免残留定时器在重建后的新行号上误动作。
    if (m_autoTimer) m_autoTimer->stop();
    m_autoRow = -1;
    m_autoTick = 0;
    updateActionButtons();

    // SCD 可能已重新导入，使 GOOSE 解析缓存失效（下次启动时重新解析）
    m_cachedScdFile.clear();

    m_model->loadFromDB(projectId);
    populateIedTree();
    onFilterChanged();
    autoResizeTableColumns();
    // 注：打开工程/重新加载时不做 SCD desc 应用——SCD 导入时已用
    // extractDoiDescs 同源解析并入库，loadFromDB 直接读出，避免重复解析大文件
}

void Simu61850Controller::autoResizeTableColumns()
{
    // 统一走公共辅助：resizeColumnsToContents + padding 补偿（QSS 单元格 padding 防截断）
    resizeTableColumnsToContents(m_view.points);
}

void Simu61850Controller::shutdown()
{
    if (m_autoTimer) m_autoTimer->stop();
    m_autoRow = -1;
    if (m_server && m_serverEverStarted) m_server->stopServer();
    m_clientAssociations.clear();
    m_clientReportControls.clear();
    m_clientSubmittedReportCounts.clear();
    m_clientLastReportTimes.clear();
    m_pendingReportControlEnabledCount = 0;
    m_pendingReportControlDisabledCount = 0;
    emit clientCountChanged(0);
    emit reportReadinessChanged();
    updateClientSessionTable();
    stopGoose();
    if (m_model) m_model->clear();
    if (m_iedModel) m_iedModel->clear();
    // 清空 IED/FC/类型过滤下拉
    if (m_view.iedFilter) {
        m_view.iedFilter->blockSignals(true);
        m_view.iedFilter->clear();
        m_view.iedFilter->addItem("全部");
        m_view.iedFilter->blockSignals(false);
    }
    if (m_view.fcFilter) {
        m_view.fcFilter->blockSignals(true);
        m_view.fcFilter->clear();
        m_view.fcFilter->addItem("全部");
        m_view.fcFilter->blockSignals(false);
    }
    if (m_view.typeFilter) {
        m_view.typeFilter->blockSignals(true);
        m_view.typeFilter->clear();
        m_view.typeFilter->addItems({"全部", "遥信", "遥测", "遥控", "遥调"});
        m_view.typeFilter->blockSignals(false);
    }
}

void Simu61850Controller::refreshIpLabels()
{
    if (m_mode == Mode::Standalone)
        return;
    int projectId = DBManager::instance().isProjectOpen()
                     ? DBManager::instance().currentProjectId() : 0;
    // 61850 是服务端，仅展示当前 A/B 网对应的本机监听 IP。
    const Protocol61850Config pcfg = DBManager::instance().loadProtocol61850Config(projectId);
    m_clientReadinessConfig = {pcfg.remoteDeviceClientIp,
                               pcfg.monitoringBackendClientIp};
    const QString localIp = pcfg.dualNetworkEnabled
        ? QStringLiteral("A:%1  B:%2")
              .arg(pcfg.localIp.isEmpty() ? QStringLiteral("---") : pcfg.localIp,
                   pcfg.localIpB.isEmpty() ? QStringLiteral("---") : pcfg.localIpB)
        : ((pcfg.netType == "B") ? pcfg.localIpB : pcfg.localIp);

    if (m_view.localIp)
        m_view.localIp->setText(localIp.isEmpty() ? "---" : localIp);

    // 本机监听 IP 未配置时不允许启动 61850 服务。
    updateActionButtons();
    updateClientSessionTable();
}

bool Simu61850Controller::hasIpConfig() const
{
    if (m_mode == Mode::Standalone)
        return !m_standaloneIp.isEmpty() && m_standalonePort > 0;
    int projectId = DBManager::instance().isProjectOpen()
                     ? DBManager::instance().currentProjectId() : 0;
    const Protocol61850Config pcfg = DBManager::instance().loadProtocol61850Config(projectId);
    if (pcfg.dualNetworkEnabled)
        return !pcfg.localIp.isEmpty() && !pcfg.localIpB.isEmpty();
    const QString localIp = (pcfg.netType == "B") ? pcfg.localIpB : pcfg.localIp;
    // 本模块是服务端，远动客户端 IP 不能替代本机监听地址。
    return !localIp.isEmpty();
}

void Simu61850Controller::appendEvent(const QString &event)
{
    appendEventToList(m_view.events, event);
    // 模拟器业务事件同步写入系统日志（log.sim），便于事后排查
    qCInfo(logSim, "%s", qUtf8Printable(event));
}

void Simu61850Controller::updateStatusBar()
{
    auto *lbl = m_view.status;
    if (!lbl)
        return;
    // 服务被 stopServer/releaseServer 释放后 m_server 为空，此时必然已停止：
    // 不能提前返回，否则标签会残留上一次的“运行中”。
    const Ported61850Server::ServerState state =
        m_server ? m_server->state() : Ported61850Server::Stopped;

    switch (state) {
    case Ported61850Server::Running:
        lbl->setText("● 运行中");
        lbl->setStyleSheet("color: green; font-weight: bold;");
        break;
    case Ported61850Server::Starting:
        lbl->setText("● 启动中...");
        lbl->setStyleSheet("color: orange; font-weight: bold;");
        break;
    case Ported61850Server::Stopped:
    default:
        lbl->setText("● 已停止");
        lbl->setStyleSheet("color: red; font-weight: bold;");
        break;
    }
}

void Simu61850Controller::updateStatsBar()
{
    auto *lbl = m_view.stats;
    if (!lbl)
        return;

    QString scdFile = "---";
    if (!m_scdFile.isEmpty())
        scdFile = QFileInfo(m_scdFile).fileName();

    int iedCount = m_model ? m_model->uniqueIEDNames().size() : 0;
    int clientsA = 0;
    int clientsB = 0;
    for (const auto &association : m_clientAssociations) {
        if (association.networkLeg == QStringLiteral("A"))
            ++clientsA;
        else if (association.networkLeg == QStringLiteral("B"))
            ++clientsB;
    }

    int remoteReady = 0;
    int backendReady = 0;
    for (const Iec61850ClientReceiverSession &session : clientReceiverSessions()) {
        if (!session.reportEnabled)
            continue;
        const Iec61850ClientRole role = Iec61850ClientReadinessPolicy::roleForRemoteIp(
            session.remoteIp, m_clientReadinessConfig);
        if (role == Iec61850ClientRole::RemoteDevice)
            ++remoteReady;
        else if (role == Iec61850ClientRole::MonitoringBackend)
            ++backendReady;
    }
    QString stats = QString("SCD：%1   IED：%2   Client：%3(A:%4/B:%5)   "
                            "RptEna：远动%6/后台%7   模型更新：%8")
        .arg(scdFile)
        .arg(iedCount)
        .arg(clientCount())
        .arg(clientsA)
        .arg(clientsB)
        .arg(remoteReady)
        .arg(backendReady)
        .arg(reportCount());
    if (m_gooseRunning) {
        stats += QString("   GOOSE发:%1 收:%2")
                     .arg(m_goosePublishedCount)
                     .arg(m_gooseReceivedCount);
    }
    lbl->setText(stats);
}

bool Simu61850Controller::isServerRunning() const
{
    return m_server && m_server->isRunning();
}

bool Simu61850Controller::isServerActive() const
{
    return m_server && m_server->state() != Ported61850Server::Stopped;
}

int Simu61850Controller::clientCount() const
{
    return m_clientAssociations.size();
}

int Simu61850Controller::reportCount() const
{
    return m_server ? m_server->reportCount() : 0;
}

QVector<Iec61850ClientReceiverSession> Simu61850Controller::clientReceiverSessions() const
{
    QVector<Iec61850ClientReceiverSession> sessions;
    sessions.reserve(m_clientAssociations.size());
    for (auto it = m_clientAssociations.cbegin(); it != m_clientAssociations.cend(); ++it) {
        const PowerComm::Iec61850::AssociationInfo &association = it.value();
        sessions.append({association.associationId, association.remoteIp,
                 association.iedName, true,
                         !m_clientReportControls.value(association.associationId).isEmpty()});
    }
    return sessions;
}

QString Simu61850Controller::clientReceiverStatus(Iec61850ClientRole role) const
{
    const QString expectedIp = role == Iec61850ClientRole::RemoteDevice
        ? m_clientReadinessConfig.remoteDeviceClientIp.trimmed()
        : (role == Iec61850ClientRole::MonitoringBackend
            ? m_clientReadinessConfig.monitoringBackendClientIp.trimmed() : QString());
    if (expectedIp.isEmpty())
        return QStringLiteral("未配置源 IP");
    if (!isServerRunning())
        return QStringLiteral("服务未启动");

    int connectedCount = 0;
    int reportEnabledCount = 0;
    for (const Iec61850ClientReceiverSession &session : clientReceiverSessions()) {
        if (Iec61850ClientReadinessPolicy::roleForRemoteIp(
                session.remoteIp, m_clientReadinessConfig) != role) {
            continue;
        }
        if (session.connected)
            ++connectedCount;
        if (session.connected && session.reportEnabled)
            ++reportEnabledCount;
    }
    if (connectedCount == 0)
        return QStringLiteral("等待连接");
    return QStringLiteral("已连接 %1 个，RptEna 已启用 %2 个")
        .arg(connectedCount).arg(reportEnabledCount);
}

QString Simu61850Controller::clientReceiverStatusForIp(const QString &ip) const
{
    if (ip.trimmed().isEmpty())
        return QStringLiteral("未配置源 IP");
    if (!isServerRunning())
        return QStringLiteral("服务未启动");
    int connected = 0;
    int enabled = 0;
    for (const auto &session : clientReceiverSessions()) {
        if (session.remoteIp != ip.trimmed() || !session.connected)
            continue;
        ++connected;
        enabled += session.reportEnabled ? 1 : 0;
    }
    return connected == 0 ? QStringLiteral("等待连接")
        : QStringLiteral("已连接 %1，RptEna %2").arg(connected).arg(enabled);
}

bool Simu61850Controller::hasRequiredReportReceivers() const
{
    if (!isServerRunning())
        return false;
    // 就绪只要求任一 Client 已连接；RptEna 仅作会话展示信息，不再作为
    // 转发准入条件。实际发点还会在 isPointReady 中按目标 IED 再校验一次。
    const QVector<Iec61850ClientReceiverSession> sessions = clientReceiverSessions();
    for (const Iec61850ClientReceiverSession &session : sessions) {
        if (session.connected)
            return true;
    }
    return false;
}

void Simu61850Controller::reloadClientReadinessConfig()
{
    if (m_mode == Mode::Project && DBManager::instance().isProjectOpen()) {
        const Protocol61850Config config = DBManager::instance().loadProtocol61850Config(
            DBManager::instance().currentProjectId());
        m_clientReadinessConfig = {config.remoteDeviceClientIp,
                                   config.monitoringBackendClientIp};
        Iec61850ReceiverConfig receivers;
        if (Iec61850ReceiverConfigPolicy::decode(config.receiverNetworkJson, &receivers)) {
            for (const auto &receiver : receivers.receivers) {
                if (receiver.enabled)
                    m_clientReadinessConfig.receiverRoles.insert(receiver.ip.trimmed(),
                        receiver.role == "remote" ? Iec61850ClientRole::RemoteDevice
                                                  : Iec61850ClientRole::MonitoringBackend);
            }
        }
    }
    updateClientSessionTable();
    updateStatsBar();
    emit reportReadinessChanged();
}

bool Simu61850Controller::isPointReady(const QString &ref, int pointType) const
{
    if (!isServerRunning() || !m_model || !m_server)
        return false;
    const int row = m_model->findRowByRef(ref);
    if (row < 0)
        return false;
    const Simu61850Point &point = m_model->pointAt(row);
    // 正式主厂站转发必须要求目标 Reference 所属 IED 已建立 association。
    // 其他 IED 在线只能说明 Server 存在客户端，不能证明当前点具备接收方。
    if (!point.running)
        return false;
    const int targetType = point.pointType;
    const bool typeCompatible =
        (pointType == PointType::YX && targetType == PointType::YX)
        || (pointType == PointType::YC && targetType == PointType::YC);
    return typeCompatible && m_server->hasDataReference(ref)
        && Iec61850ClientReadinessPolicy::isForwardingReady(
            point.iedName, clientReceiverSessions(), m_clientReadinessConfig);
}

bool Simu61850Controller::simulateYX(const QString &ref, bool on, quint8 quality,
                                     const QDateTime &timestamp)
{
    // 服务未运行时落地值不会对外生效，直接拒绝，避免界面值与实际不符
    if (!isServerRunning()) return false;
    if (!m_model) return false;
    const int row = m_model->findRowByRef(ref);
    if (row < 0 || !isPointReady(ref, PointType::YX)) return false;
    m_forwardUpdateInProgress = true;
    m_forwardUpdateSucceeded = false;
    const bool modelUpdated = m_model->setYXValue(row, on, quality, timestamp);
    m_forwardUpdateInProgress = false;
    return modelUpdated && m_forwardUpdateSucceeded;
}

bool Simu61850Controller::simulateYC(const QString &ref, double value, quint8 quality,
                                     const QDateTime &timestamp)
{
    if (!isServerRunning()) return false;
    if (!m_model) return false;
    const int row = m_model->findRowByRef(ref);
    if (row < 0 || !isPointReady(ref, PointType::YC)) return false;
    m_forwardUpdateInProgress = true;
    m_forwardUpdateSucceeded = false;
    const bool modelUpdated = m_model->setYCSimValue(row, value, quality, timestamp);
    m_forwardUpdateInProgress = false;
    return modelUpdated && m_forwardUpdateSucceeded;
}

bool Simu61850Controller::readYXValue(const QString &ref, bool &value) const
{
    if (!m_model)
        return false;
    const int row = m_model->findRowByRef(ref);
    if (row < 0 || m_model->pointAt(row).pointType != PointType::YX)
        return false;
    value = m_model->pointAt(row).currentValue.toBool();
    return true;
}

void Simu61850Controller::populateIedTree()
{
    if (!m_iedModel || !m_model) return;

    m_iedModel->clear();
    m_iedModel->setHorizontalHeaderLabels({"IED名称", "状态"});

    auto ieds = m_model->uniqueIEDNames();
    for (const auto &ied : ieds) {
        auto *item = new QStandardItem(ied);
        item->setEditable(false);
        // 状态文本/颜色由 updateIedTreeStatus() 按服务与连接状态统一刷新
        auto *statusItem = new QStandardItem();
        statusItem->setEditable(false);
        m_iedModel->appendRow({item, statusItem});
    }

    // 更新 IED / FC 过滤下拉
    reloadComboItems(m_view.iedFilter, ieds);
    reloadComboItems(m_view.fcFilter, m_model->uniqueFCs());

    // IED 名称列按内容自适应并补偿 QSS padding，避免名称被截断
    m_view.iedTree->resizeColumnToContents(0);
    m_view.iedTree->setColumnWidth(0, m_view.iedTree->columnWidth(0) + 24);
    m_view.iedTree->setColumnWidth(1, 140);

    updateIedTreeStatus();
}

void Simu61850Controller::updateIedTreeStatus()
{
    if (!m_iedModel) return;

    // 服务停止 → 全部"停止"；运行中按客户端连接区分"通信中/未连接"
    const bool srvRunning = m_server && m_server->isRunning();
    QMap<QString, int> iedClientCount;
    QMap<QString, int> iedAClientCount;
    QMap<QString, int> iedBClientCount;
    QSet<QString> connectedIeds;
    for (const auto &association : m_clientAssociations) {
        ++iedClientCount[association.iedName];
        if (!association.iedName.isEmpty())
            connectedIeds.insert(association.iedName);
        if (association.networkLeg == QStringLiteral("A"))
            ++iedAClientCount[association.iedName];
        else if (association.networkLeg == QStringLiteral("B"))
            ++iedBClientCount[association.iedName];
    }

    for (int i = 0; i < m_iedModel->rowCount(); ++i) {
        auto *nameItem = m_iedModel->item(i, 0);
        auto *statusItem = m_iedModel->item(i, 1);
        if (!nameItem || !statusItem) continue;
        const QString ied = nameItem->text();
        const int clients = iedClientCount.value(ied, 0);

        if (!srvRunning) {
            statusItem->setText("停止");
            statusItem->setForeground(QBrush(Qt::gray));
        } else if (clients > 0) {
            const int aClients = iedAClientCount.value(ied, 0);
            const int bClients = iedBClientCount.value(ied, 0);
            if (aClients > 0 && bClients > 0)
                statusItem->setText(QString("双网在线(A%1/B%2)").arg(aClients).arg(bClients));
            else if (aClients > 0)
                statusItem->setText(QString("A网在线(%1)").arg(aClients));
            else if (bClients > 0)
                statusItem->setText(QString("B网在线(%1)").arg(bClients));
            else
                statusItem->setText(QString("通信中(%1)").arg(clients));
            statusItem->setForeground(QBrush(Qt::darkGreen));
        } else {
            statusItem->setText("未连接");
            statusItem->setForeground(QBrush(QColor(200, 110, 0)));
        }
    }

    // 点表行灰显联动：批量更新避免每个 IED 都重复扫描完整点表。
    if (m_model)
        m_model->setIedRunningStates(srvRunning, connectedIeds);
}

void Simu61850Controller::updateClientSessionTable()
{
    if (!m_view.clientSessions)
        return;
    m_view.clientSessions->setRowCount(0);
    const QList<quint64> associationIds = m_clientAssociations.keys();
    for (quint64 associationId : associationIds) {
        const PowerComm::Iec61850::AssociationInfo association =
            m_clientAssociations.value(associationId);
        const int row = m_view.clientSessions->rowCount();
        m_view.clientSessions->insertRow(row);
        const Iec61850ClientRole role = Iec61850ClientReadinessPolicy::roleForRemoteIp(
            association.remoteIp, m_clientReadinessConfig);
        const QSet<QString> reportControls = m_clientReportControls.value(associationId);
        QStringList reportReferences = reportControls.values();
        reportReferences.sort();
        const quint64 submittedCount = m_clientSubmittedReportCounts.value(associationId);
        const QDateTime lastReportAt = m_clientLastReportTimes.value(associationId);
        const QString iedAndLeg = association.networkLeg.isEmpty()
            ? association.iedName
            : QStringLiteral("%1 / %2网").arg(association.iedName, association.networkLeg);
        const QString reportState = reportReferences.isEmpty()
            ? QStringLiteral("未启用")
            : QStringLiteral("已启用（%1）").arg(reportReferences.join(QStringLiteral("；")));
        const QStringList cells{
            Iec61850ClientReadinessPolicy::roleName(role),
            QString::number(associationId), association.remoteIp, iedAndLeg,
            QStringLiteral("已连接"), reportState, QString::number(submittedCount),
            lastReportAt.isValid()
                ? lastReportAt.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz"))
                : QStringLiteral("---")};
        for (int column = 0; column < cells.size(); ++column) {
            auto *item = new QTableWidgetItem(cells.at(column));
            item->setToolTip(cells.at(column));
            if (column == 0) {
                item->setForeground(role == Iec61850ClientRole::Unknown
                    ? QBrush(QColor(200, 110, 0)) : QBrush(Qt::darkGreen));
            } else if (column == 5 && reportReferences.isEmpty()) {
                item->setForeground(QBrush(QColor(200, 110, 0)));
            }
            m_view.clientSessions->setItem(row, column, item);
        }
    }
}

void Simu61850Controller::scheduleClientSessionTableRefresh()
{
    if (!m_clientSessionRefreshTimer || m_clientSessionRefreshTimer->isActive())
        return;
    m_clientSessionRefreshTimer->start(200);
}

bool Simu61850Controller::hasActiveReceiver() const
{
    // 变位/赋值产生的 Report 需 MMS 客户端接收；GOOSE 为广播报文，
    // 无 MMS 客户端时仍可发布，故二者任一存在即视为有接收方
    if (!m_server || !m_server->isRunning()) return false;
    return clientCount() > 0 || m_gooseRunning;
}

bool Simu61850Controller::isPointOperable(int row) const
{
    if (!m_model || row < 0 || row >= m_model->pointCount())
        return false;
    // GOOSE 是广播发送，不依赖 MMS association，但只有 DataSet 中的点
    // 才有真实发布目标。MMS-only 模式仍要求所属 IED 已连接。
    const Simu61850Point &point = m_model->pointAt(row);
    return point.running || (m_gooseRunning && isGoosePoint(point.reference));
}

bool Simu61850Controller::isGoosePoint(const QString &reference) const
{
    if (!m_gooseRunning)
        return false;
    for (const auto &channel : m_gooseChannels) {
        if (Iec61850Simu::pointHasReceiver(false, true, channel.refs, reference))
            return true;
    }
    return false;
}

void Simu61850Controller::updateActionButtons()
{
    const bool running  = m_server && m_server->isRunning();
    const bool starting = m_server && m_server->state() == Ported61850Server::Starting;
    // 变位/赋值/批量发送类操作需存在接收方，避免无连接时空转
    const bool hasReceiver = hasActiveReceiver();

    // 启动按钮：服务未运行/未启动中，且本机监听 IP 已配置。
    if (m_view.start == m_view.stop) {
        m_view.start->setText(running || starting
            ? QStringLiteral("停止61850服务") : QStringLiteral("启动61850服务"));
        m_view.start->setEnabled(running || starting || hasIpConfig());
    } else {
        if (m_view.start)
            m_view.start->setEnabled(!running && !starting && hasIpConfig());
        if (m_view.stop)
            m_view.stop->setEnabled(running || starting);
    }
    if (m_view.sendAll)   m_view.sendAll->setEnabled(hasReceiver);
    if (m_view.autoStart) m_view.autoStart->setEnabled(hasReceiver);
    // 自动模拟停止按钮仅在自动模拟已启动时可用（onAutoStart/onAutoStop 再调整）
    if (m_view.autoStop)
        m_view.autoStop->setEnabled(m_autoTimer && m_autoTimer->isActive());
    if (m_view.resetYx)   m_view.resetYx->setEnabled(hasReceiver);
    if (m_view.resetAll)  m_view.resetAll->setEnabled(hasReceiver);
}

void Simu61850Controller::waitForServerReady(const QString &ip, int port)
{
    // 模态对话框：加载 SCD/初始化协议栈期间阻止用户点击主窗口任何控件
    QDialog dlg(m_window);
    dlg.setModal(true);
    dlg.setWindowTitle("启动 61850 服务");
    dlg.setWindowFlags(dlg.windowFlags() & ~Qt::WindowCloseButtonHint);   // 禁止手动关闭
    dlg.setFixedWidth(360);

    auto *lay = new QVBoxLayout(&dlg);
    lay->addWidget(new QLabel(QString("正在加载 SCD 并启动 61850 服务\n(%1:%2)，请稍候...")
                                  .arg(ip).arg(port), &dlg));
    auto *bar = new QProgressBar(&dlg);
    bar->setRange(0, 100);
    bar->setValue(0);
    bar->setTextVisible(false);
    lay->addWidget(bar);

    // 忙指示动画：QSS 下不定进度条（range 0,0）不滚动（样式表不驱动动画），
    // 大 SCD 加载期间看起来像"卡死"。改用定时器驱动的确定进度条（0→100 循环），
    // 保证加载期间界面明确"在动"。
    QTimer anim;
    anim.setInterval(120);
    int phase = 0;
    QObject::connect(&anim, &QTimer::timeout, &dlg, [bar, &phase]() {
        phase = (phase + 4) % 101;
        bar->setValue(phase);
    });
    anim.start();

    // 超时看门狗：SCD 过大（如 20MB+）或加载挂起时，模态可能长时间无结果；
    // 120 秒后询问继续等待还是取消，避免用户只能杀进程退出。
    QTimer watchdog;
    watchdog.setSingleShot(true);
    watchdog.setInterval(120000);
    QObject::connect(&watchdog, &QTimer::timeout, &dlg, [&]() {
        const QMessageBox::StandardButton ret = QMessageBox::question(
            &dlg, "启动 61850 服务",
            "SCD 加载超过 120 秒仍未完成，可能仍在解析大文件。\n继续等待还是取消？",
            QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);
        if (ret == QMessageBox::No)
            dlg.reject();          // 取消等待；服务仍在后台继续加载（stateChanged 正常回调）
        else
            watchdog.start();      // 再等一轮
    });
    watchdog.start();

    // 服务进入 Running/Stopped 即关闭进度条；最小显示 300ms 防一闪而过。
    // stateChanged 为排队信号，由 dlg.exec() 的本地事件循环处理
    QElapsedTimer minTimer;
    minTimer.start();
    QMetaObject::Connection conn;
    const auto finishWait = [&](Ported61850Server::ServerState s) {
        if (Iec61850Simu::serverStartHasFinished(
                s, Ported61850Server::Stopped, Ported61850Server::Running)) {
            QObject::disconnect(conn);
            const qint64 remain = 300 - minTimer.elapsed();
            if (remain <= 0)
                dlg.accept();
            else
                QTimer::singleShot(remain, &dlg, &QDialog::accept);
        }
    };
    conn = connect(m_server.get(), &Ported61850Server::stateChanged, &dlg,
                   finishWait);

    // 防御性轮询：即使将来通信门面再次出现跨线程信号注册遗漏，等待框也能从
    // 线程安全的 state() 查询发现终态，不会让已启动的服务卡满 120 秒。
    QTimer statePoll;
    statePoll.setInterval(100);
    QObject::connect(&statePoll, &QTimer::timeout, &dlg, [&]() {
        finishWait(m_server->state());
    });
    statePoll.start();

    // PowerCommCore 对“已经 Running”的重复启动会直接返回成功，不会再次发出
    // stateChanged；同时启动线程也可能在上面的连接建立前已经完成。连接后主动
    // 读取一次当前状态，既覆盖重复启动，也消除检查状态与订阅信号之间的竞态。
    const bool finishedBeforeExec = Iec61850Simu::serverStartHasFinished(
        m_server->state(), Ported61850Server::Stopped, Ported61850Server::Running);
    if (!finishedBeforeExec)
        dlg.exec();
    QObject::disconnect(conn);
    statePoll.stop();
    anim.stop();
    watchdog.stop();

    // 启动失败：进度条关闭后在主窗口上下文弹错，避免嵌套在进度条内
    if (m_server->state() == Ported61850Server::Stopped && !m_lastStartError.isEmpty()) {
        QMessageBox::warning(m_window, "61850服务", m_lastStartError);
        m_lastStartError.clear();
    }
}

// 弹出遥测/遥调值输入对话框；确认则写入模拟值并返回 true（可选通过 outValue 回传输入值）
bool Simu61850Controller::askYCValue(int row, const QString &title, double *outValue)
{
    const auto &pt = m_model->pointAt(row);
    bool ok = false;
    const double val = QInputDialog::getDouble(m_window, title,
        QString("Reference: %1\n当前值: %2").arg(pt.reference)
            .arg(pt.currentValue.toDouble()),
        pt.currentValue.toDouble(), -100000, 100000, 2, &ok);
    if (!ok)
        return false;
    m_model->setYCSimValue(row, val);
    if (outValue) *outValue = val;
    return true;
}

void Simu61850Controller::onStart()
{
    if (m_mode == Mode::Standalone) {
        if (m_scdFile.isEmpty() || !QFileInfo::exists(m_scdFile)) {
            QMessageBox::warning(m_window, "61850服务", "请先选择有效的 SCD 文件。");
            return;
        }
        if (!ensureServer())
            return;
        m_server->setScdFile(m_scdFile);
        QVector<PowerComm::Iec61850::IedNetworkBinding> bindings;
        for (const IEDInfo &ied : m_standaloneIeds) {
            if (!m_standaloneSelectedIeds.isEmpty()
                && !m_standaloneSelectedIeds.contains(ied.name)) {
                continue;
            }
            for (const AccessPointInfo &accessPoint : ied.accessPoints) {
                if ((m_standaloneDualNetworkEnabled || !m_standaloneUseBNetwork)
                    && !accessPoint.ip.trimmed().isEmpty()) {
                    bindings.append({accessPoint.ip.trimmed(), ied.name, QStringLiteral("A")});
                }
                if ((m_standaloneDualNetworkEnabled || m_standaloneUseBNetwork)
                    && !accessPoint.ipB.trimmed().isEmpty()) {
                    bindings.append({accessPoint.ipB.trimmed(), ied.name, QStringLiteral("B")});
                }
            }
        }
        // 单网只发布当前网侧；双网要求每个所选 IED 同时具有 A/B 服务地址。
        const QString bindingError = validateServiceBindings(
            bindings, m_standaloneDualNetworkEnabled);
        if (!bindingError.isEmpty()) {
            QMessageBox::warning(m_window, "61850服务", bindingError);
            releaseServer();
            return;
        }
        m_server->setIedBindings(bindings);
        const QStringList enabledIeds = m_standaloneSelectedIeds.isEmpty()
            ? (m_model ? m_model->uniqueIEDNames() : QStringList())
            : m_standaloneSelectedIeds;
        m_server->setIedFilter(enabledIeds);
        m_lastStartError.clear();
        const PowerComm::Status status = m_server->startServer(
            m_standaloneIp, m_standalonePort);
        if (!status) {
            QMessageBox::warning(m_window, "61850服务", status.error().message);
            releaseServer();
        } else {
            m_serverEverStarted = true;
            waitForServerReady(m_standaloneIp, m_standalonePort);
            if (m_server && m_server->state() == Ported61850Server::Stopped)
                releaseServer();
        }
        updateStatusBar();
        updateStatsBar();
        return;
    }

    // 未打开工程时不允许启动：没有点表与配置，起一个空服务没有意义
    if (!DBManager::instance().isProjectOpen()) {
        QMessageBox::information(m_window, "61850服务", "请先打开工程！");
        return;
    }
    int projectId = DBManager::instance().currentProjectId();

    // 读取已保存的 61850 协议配置（网卡/本机IP/MMS端口），决定仿真服务绑定地址
    const Protocol61850Config cfg = DBManager::instance().loadProtocol61850Config(projectId);
    m_clientReadinessConfig = {cfg.remoteDeviceClientIp,
                               cfg.monitoringBackendClientIp};
    const QString configError = Iec61850DualNetworkPolicy::validateConfig(cfg);
    if (!configError.isEmpty()) {
        QMessageBox::warning(m_window, "61850服务", configError);
        appendEvent(QStringLiteral("启动失败: ") + configError);
        return;
    }
    QString netcard = (cfg.netType == "B") ? cfg.netcardB : cfg.netcard;
    int mmsPort = cfg.mmsPort;

    // 服务器、本机副 IP 和 IED 过滤必须使用同一份已保存选择；
    // 显式“全不选”不能传成空过滤，否则底层会将空集合解释为全部 IED。
    const QVector<QVariantMap> iedRows = DBManager::instance().loadIeds();
    QStringList allIedNames;
    for (const QVariantMap &iedRow : iedRows) {
        const QString name = iedRow.value("name").toString().trimmed();
        if (!name.isEmpty() && !allIedNames.contains(name))
            allIedNames.append(name);
    }
    const QStringList configuredIeds = Iec61850DualNetworkPolicy::resolveSelectedIeds(
        allIedNames, cfg.selectedIeds);
    if (configuredIeds.isEmpty()) {
        const QString error = QStringLiteral("未选择任何 IED，无法启动 61850 服务。");
        QMessageBox::warning(m_window, "61850服务", error);
        appendEvent(QStringLiteral("启动失败: ") + error);
        return;
    }

    QVector<PowerComm::Iec61850::IedNetworkBinding> bindings;
    QHash<QString, QStringList> expectedAddressesByLeg;
    QStringList enabledIeds;
    for (const QVariantMap &iedRow : iedRows) {
        const QString name = iedRow.value("name").toString().trimmed();
        if (!configuredIeds.contains(name))
            continue;
        const QString ipA = iedRow.value("ip").toString().trimmed();
        const QString ipB = iedRow.value("ip_b").toString().trimmed();
        if (!ipA.isEmpty() && (cfg.dualNetworkEnabled || cfg.netType != "B")) {
            bindings.append({ipA, name, QStringLiteral("A")});
            expectedAddressesByLeg[QStringLiteral("A")].append(ipA);
            if (!enabledIeds.contains(name))
                enabledIeds.append(name);
        }
        if (!ipB.isEmpty() && (cfg.dualNetworkEnabled || cfg.netType == "B")) {
            bindings.append({ipB, name, QStringLiteral("B")});
            expectedAddressesByLeg[QStringLiteral("B")].append(ipB);
            if (!enabledIeds.contains(name))
                enabledIeds.append(name);
        }
    }
    // 兼容重构前保存的配置：单网只加载当前网侧有地址的 IED，
    // 防止“Server Running 但所有显式绑定均为空”的伪启动。
    if (enabledIeds.isEmpty()) {
        const QString leg = cfg.netType == "B" ? QStringLiteral("B") : QStringLiteral("A");
        const QString error = QStringLiteral("所选 IED 均未配置%1网服务 IP，无法启动。").arg(leg);
        QMessageBox::warning(m_window, "61850服务", error);
        appendEvent(QStringLiteral("启动失败: ") + error);
        return;
    }
    const QString bindingError = validateServiceBindings(bindings, cfg.dualNetworkEnabled);
    if (!bindingError.isEmpty()) {
        QMessageBox::warning(m_window, "61850服务", bindingError);
        appendEvent(QStringLiteral("启动失败: ") + bindingError);
        return;
    }

    // 双网使用同一个 MMS Server，启动前逐腿确认主 IP 与所选 IED 副 IP。
    const QVector<QPair<QString, QPair<QString, QString>>> endpoints =
        cfg.dualNetworkEnabled
            ? QVector<QPair<QString, QPair<QString, QString>>>{
                  {QStringLiteral("A"), {cfg.netcard, cfg.localIp}},
                  {QStringLiteral("B"), {cfg.netcardB, cfg.localIpB}}}
            : QVector<QPair<QString, QPair<QString, QString>>>{
                  {cfg.netType == "B" ? QStringLiteral("B") : QStringLiteral("A"),
                   {netcard, cfg.netType == "B" ? cfg.localIpB : cfg.localIp}}};
    for (const auto &endpoint : endpoints) {
        const QString leg = endpoint.first;
        const QString card = endpoint.second.first;
        const QString configuredIp = endpoint.second.second;
        if (card.trimmed().isEmpty() || configuredIp.trimmed().isEmpty()) {
            QMessageBox::warning(m_window, "61850服务",
                QString("%1网的网卡或本机IP未配置，无法启动服务。").arg(leg));
            return;
        }
        const WISCOM::NETWORK::NetcardInfo nci =
            WISCOM::NETWORK::getNetcardInfoByName(card);
        if (!nci.valid || nci.ip != configuredIp) {
            QMessageBox::warning(m_window, "61850服务",
                QString("%1网网卡“%2”当前IP为 %3，与配置IP %4 不一致，无法启动服务。")
                    .arg(leg, card, nci.valid ? nci.ip : QStringLiteral("未就绪"), configuredIp));
            appendEvent(QString("启动失败: %1网网卡 %2 未就绪或IP不一致").arg(leg, card));
            return;
        }
        const QStringList missing = WISCOM::NETWORK::missingIpv4Addresses(
            nci.ipv4Addresses, expectedAddressesByLeg.value(leg));
        if (!missing.isEmpty()) {
            const QString error = QStringLiteral("%1网网卡“%2”缺少所选 IED 服务 IP：\n%3")
                                      .arg(leg, card, missing.join(QStringLiteral("\n")));
            QMessageBox::warning(m_window, "61850服务", error);
            appendEvent(QStringLiteral("启动失败: ") + error);
            return;
        }
    }

    if (!ensureServer())
        return;

    // 网卡与主 IP 已验证；监听所有本机地址以同时承载绑定到该网卡的 IED 辅助 IP。
    const QString ip = "0.0.0.0";
    int port = mmsPort > 0 ? mmsPort : 102;

    // 加载点表
    if (projectId > 0 && m_model) {
        m_model->loadFromDB(projectId);
        populateIedTree();
        onFilterChanged();
        autoResizeTableColumns();
    }

    m_server->setIedFilter(enabledIeds);
    if (m_server) {
        // 目的 IP 决定 GetNameList 可见的 IED 域，与上面启动前回读使用同一映射。
        m_server->setIedBindings(bindings);
    }
    // 服务改为异步启动：SCD 加载/协议栈初始化在工作线程执行，界面不卡顿；
    // 启动结果通过 stateChanged/errorOccurred 信号回调（见 onServerStateChanged）
    // 本阶段只实现 MMS 双网；双网模式不启动单网 GOOSE，避免造成“双网已覆盖”的误解。
    m_goosePending = cfg.gooseEnabled && !cfg.dualNetworkEnabled;
    if (cfg.dualNetworkEnabled && cfg.gooseEnabled)
        appendEvent("双网模式当前仅启用 MMS；GOOSE 双网尚未实现，已跳过 GOOSE 启动");
    m_pendingGooseNetcard = netcard;
    m_lastStartError.clear();
    const PowerComm::Status startStatus = m_server->startServer(ip, port);
    if (!startStatus) {
        m_goosePending = false;
        QMessageBox::warning(m_window, "61850服务",
            QString("61850服务启动失败！\n绑定IP: %1  端口: %2\n\n%3")
                .arg(ip).arg(port).arg(startStatus.error().message));
        releaseServer();
    } else {
        m_serverEverStarted = true;
        // SCD 加载/协议栈初始化在工作线程执行：加载期间弹模态进度条，
        // 阻止用户点击界面上其他按钮，避免在加载中操作点表造成混乱
        waitForServerReady(ip, port);
        if (m_server && m_server->state() == Ported61850Server::Stopped)
            releaseServer();
    }

    // GOOSE 仿真依赖 MMS 服务已正常运行：改为在异步启动完成（Running）后
    // 再启动（onServerStateChanged 处理），失败时不发起无意义的提权与发包

    updateStatusBar();
    updateStatsBar();
}

void Simu61850Controller::onStop()
{
    if (m_autoTimer) m_autoTimer->stop();
    m_autoRow = -1;
    if (m_server) {
        m_server->stopServer();
        // 完整退出工作线程并释放底层全局实例，另一页面随后才能安全启动。
        releaseServer();
        onServerStateChanged(Ported61850Server::Stopped);
    }
    stopGoose();
    updateStatusBar();
    updateStatsBar();
}

bool Simu61850Controller::shutdownAndWait(int timeoutMs)
{
    if (m_autoTimer) m_autoTimer->stop();
    m_autoRow = -1;
    stopGoose();
    m_clientAssociations.clear();
    // Ported61850Server 在构造时即启动工作线程，因此即使协议尚未监听，
    // 释放前也必须走统一关停流程。
    if (!m_server)
        return true;
    return m_server->shutdownAndWait(timeoutMs);
}

void Simu61850Controller::startServer()
{
    onStart();
}

void Simu61850Controller::setExternalListenSocket(qintptr socketDescriptor)
{
    if (socketDescriptor < 0)
        return;
    if (m_server)
        m_server->setExternalListenSocket(socketDescriptor);
    else
        m_externalListenSocket = socketDescriptor;
}

void Simu61850Controller::stopServer()
{
    onStop();
}

void Simu61850Controller::applyP6DescsToModel()
{
    // 点表名称列显示中文描述，与客户端一致（客户端从 .cid 的 DOI desc 解析）：
    // 按行扫描 SCD 提取 DOI desc（O(N)，远快于 XML 流式解析）；
    // 仅在初次加载 SCD 后调用（导入已同源解析入库，此处兜底刷新）；
    // 不叠加 P6 dU 兜底（O(N×M) 遍历过慢且 SCD DOI desc 已覆盖客户端同源）
    if (!m_model)
        return;
    const QMap<QString, QString> scdDescs = loadScdDoDescs();
    if (!scdDescs.isEmpty())
        m_model->applyDoiDescs(scdDescs);
}

QMap<QString, QString> Simu61850Controller::loadScdDoDescs()
{
    // 轻量提取 SCD 的 DOI 描述（键 LD/LN.DO，与客户端 parse_cid_from_file 一致）；
    // SCD 文件未变时复用缓存，避免重复解析大文件
    if (m_scdFile.isEmpty())
        return {};
    if (m_cachedScdDescFile == m_scdFile)
        return m_scdDescCache;
    m_scdDescCache = ScdParser::extractDoiDescs(m_scdFile);
    m_cachedScdDescFile = m_scdFile;
    return m_scdDescCache;
}

void Simu61850Controller::onTableDoubleClicked(const QModelIndex &index)
{
    if (!m_model || !m_server || !m_server->isRunning()) {
        QMessageBox::information(m_window, "61850模拟",
            "请先启动61850服务！");
        return;
    }

    int row = m_proxy->mapToSource(index).row();
    const auto &pt = m_model->pointAt(row);

    // MMS 模式要求 IED 已连接；GOOSE 广播运行时不依赖 MMS 客户端。
    if (!isPointOperable(row)) {
        QMessageBox::information(m_window, "61850模拟",
            QString("IED %1 未连接且 GOOSE 未运行，不能操作该点。").arg(pt.iedName));
        return;
    }

    // 按点操作能力分派（区别于按 pointType 大类）
    switch (m_model->pointAction(row)) {
    case PointAction::Toggle: {
        // 断路器位置/遥控：bool 切换落地
        m_model->toggleYX(row);
        appendEvent(QString("%1 %2").arg(pt.pointType == PointType::YK ? "控制" : "变位")
                                     .arg(pt.reference));
        break;
    }
    case PointAction::Trigger: {
        // 保护动作：触发（置 1；已触发则先复位再触发）
        m_model->triggerYX(row);
        appendEvent(QString("触发 %1").arg(pt.reference));
        break;
    }
    case PointAction::SetValue: {
        // 遥测/遥调：弹出输入框（统一称"设置"）
        double val = 0.0;
        if (askYCValue(row, "设置值", &val))
            appendEvent(QString("%1 %2 = %3")
                            .arg(pt.pointType == PointType::YT ? "遥调" : "遥测")
                            .arg(pt.reference).arg(val));
        break;
    }
    }
}

void Simu61850Controller::onTableContextMenu(const QPoint &pos)
{
    if (!m_model) return;
    // 与双击一致：修改点数据需服务运行
    if (!m_server || !m_server->isRunning()) {
        QMessageBox::information(m_window, "61850模拟", "请先启动61850服务！");
        return;
    }

    QModelIndex index = m_view.points->indexAt(pos);
    if (!index.isValid()) return;

    // ---- 收集选中行（支持 Ctrl/Shift 多选批量）----
    QVector<int> rows;
    QItemSelectionModel *selModel = m_view.points->selectionModel();
    if (selModel) {
        const QModelIndexList selRows = selModel->selectedRows();
        for (const QModelIndex &sel : selRows) {
            const int r = m_proxy->mapToSource(sel).row();
            if (r >= 0 && !rows.contains(r))
                rows.append(r);
        }
    }
    // 右键点击的行不在选中集中 → 单选该行（与表格当前选中保持一致）
    if (!rows.contains(m_proxy->mapToSource(index).row())) {
        rows.clear();
        rows.append(m_proxy->mapToSource(index).row());
        if (selModel)
            selModel->select(index, QItemSelectionModel::ClearAndSelect
                                        | QItemSelectionModel::Rows);
    }
    if (rows.isEmpty())
        return;

    // 过滤当前不可操作的点；GOOSE 广播运行时不依赖 MMS 客户端。
    QVector<int> operable;
    for (int r : qAsConst(rows)) {
        if (isPointOperable(r))
            operable.append(r);
    }
    if (operable.isEmpty()) {
        QMessageBox::information(m_window, "61850模拟",
            "所选点所属 IED 均未连接且 GOOSE 未运行，不能操作。");
        return;
    }
    if (operable.size() != rows.size())
        appendEvent(QString("已跳过 %1 个当前不可操作的点")
                        .arg(rows.size() - operable.size()));
    rows = operable;

    QMenu menu(m_window);

    // ---- 多选：同类型提供批量操作；类型不一致给出提示 ----
    if (rows.size() > 1) {
        const int firstType = m_model->pointAt(rows.first()).pointType;
        bool sameType = true;
        for (int r : rows) {
            if (m_model->pointAt(r).pointType != firstType) {
                sameType = false;
                break;
            }
        }
        QAction *actBatch = nullptr;
        if (sameType) {
            if (firstType == 1 || firstType == 3)
                actBatch = menu.addAction(QString("批量变位（%1 个点）").arg(rows.size()));
            else if (firstType == 2 || firstType == 4)
                actBatch = menu.addAction(QString("批量设置（%1 个点）").arg(rows.size()));
            else {
                QAction *hint = menu.addAction("所选点类型不支持批量操作");
                hint->setEnabled(false);
            }
        } else {
            QAction *hint = menu.addAction(
                QString("选中 %1 行类型不一致，无法批量操作").arg(rows.size()));
            hint->setEnabled(false);
        }

        QAction *selected = menu.exec(m_view.points->viewport()->mapToGlobal(pos));
        if (!selected || !actBatch)
            return;

        if (firstType == 1 || firstType == 3) {
            // 批量变位：全部 bool 点合↔分
            for (int r : rows)
                m_model->toggleYX(r);
            appendEvent(QString("批量变位 %1 个点").arg(rows.size()));
        } else {
            // 批量设置：弹一次输入框，应用到全部选中点
            bool ok = false;
            const double val = QInputDialog::getDouble(
                m_window, "批量设置",
                QString("为选中的 %1 个遥测/遥调点设置值：").arg(rows.size()),
                0.0, -100000, 100000, 2, &ok);
            if (!ok)
                return;
            for (int r : rows)
                m_model->setYCSimValue(r, val);
            appendEvent(QString("批量设置 %1 个点 = %2").arg(rows.size()).arg(val));
        }
        return;
    }

    // ---- 单选：常规操作 ----
    const int row = rows.first();
    const auto &pt = m_model->pointAt(row);

    QAction *actChange = nullptr;

    // 按点操作能力决定菜单文案（区别于按 pointType 大类）
    switch (m_model->pointAction(row)) {
    case PointAction::Toggle:
        actChange = menu.addAction(pt.pointType == PointType::YK
                                       ? QString("控制  %1").arg(pt.reference)
                                       : QString("变位  %1").arg(pt.reference));
        break;
    case PointAction::Trigger:
        actChange = menu.addAction(QString("触发  %1").arg(pt.reference));
        break;
    case PointAction::SetValue:
        // 遥测/遥调统一称"设置"
        actChange = menu.addAction(QString("设置  %1").arg(pt.reference));
        break;
    }

    if (!actChange) return;

    // 品质模拟：GOOD ↔ BAD（内部约定 bit5=BAD，非 IEC 104 QDS 位序）
    const bool isBad = (pt.quality & 0x20) != 0;
    QAction *actQuality = menu.addAction(isBad ? "恢复有效品质(GOOD)" : "模拟无效品质(BAD)");

    QAction *selected = menu.exec(m_view.points->viewport()->mapToGlobal(pos));
    if (!selected) return;

    if (selected == actQuality) {
        m_model->setPointQuality(row, !isBad);
        appendEvent(QString("%1 品质: %2").arg(pt.reference)
                    .arg(isBad ? "恢复GOOD" : "置为BAD(IV)"));
        return;
    }

    switch (m_model->pointAction(row)) {
    case PointAction::Toggle: {
        m_model->toggleYX(row);
        appendEvent(QString("%1 %2").arg(pt.pointType == PointType::YK ? "控制" : "变位")
                                     .arg(pt.reference));
        break;
    }
    case PointAction::Trigger: {
        m_model->triggerYX(row);
        appendEvent(QString("触发 %1").arg(pt.reference));
        break;
    }
    case PointAction::SetValue: {
        double val = 0.0;
        if (askYCValue(row, "设置值", &val))
            appendEvent(QString("%1 %2 = %3")
                            .arg(pt.pointType == PointType::YT ? "遥调" : "遥测")
                            .arg(pt.reference).arg(val));
        break;
    }
    }
}

void Simu61850Controller::onFilterChanged()
{
    if (!m_proxy) return;

    auto *leSearch = m_view.search;
    auto *cmbType = m_view.typeFilter;
    auto *cmbIed = m_view.iedFilter;
    auto *cmbFc = m_view.fcFilter;

    if (leSearch) m_proxy->setSearchText(leSearch->text());

    if (cmbType) {
        // 类型筛选（"全部" → Unknown，其余由中文名映射为 PointType 编号）
        int typeFilter = pointTypeFromName(cmbType->currentText());
        m_proxy->setTypeFilter(typeFilter);
    }

    if (cmbIed) m_proxy->setIEDFilter(cmbIed->currentText());
    if (cmbFc) m_proxy->setFCFilter(cmbFc->currentText());

    // IED 下拉 ↔ IED 树双向同步：下拉变化联动树选中（"全部"清空选中）。
    // 树点击由 onIedClicked 反向同步下拉；selectionModel 编程选中不触发 clicked，
    // 两者互不构成信号循环
    if (cmbIed && m_iedModel && m_view.iedTree->selectionModel()) {
        const QString ied = cmbIed->currentText();
        if (ied.isEmpty() || ied == "全部") {
            m_view.iedTree->selectionModel()->clearSelection();
        } else {
            for (int i = 0; i < m_iedModel->rowCount(); ++i) {
                auto *nameItem = m_iedModel->item(i, 0);
                if (nameItem && nameItem->text() == ied) {
                    const QModelIndex idx = m_iedModel->index(i, 0);
                    m_view.iedTree->selectionModel()->select(
                        idx, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
                    m_view.iedTree->scrollTo(idx);
                    break;
                }
            }
        }
    }

    // 过滤变化仅刷新视图，不再每次调整列宽（大点表下逐键触发 resize 会卡顿）；
    // 列宽只在加载/重载完成时统一调整一次
    updateStatsBar();
}

void Simu61850Controller::onIedClicked(const QModelIndex &index)
{
    if (!m_iedModel || !m_proxy) return;

    // 始终取第0列（IED名称），避免点击"状态"列时误取
    QModelIndex nameIndex = m_iedModel->index(index.row(), 0);
    QString iedName = m_iedModel->data(nameIndex, Qt::DisplayRole).toString();
    if (iedName.isEmpty()) return;

    // 过滤该 IED 的点
    m_proxy->setIEDFilter(iedName);

    // 更新 IED 下拉
    auto *cmbIed = m_view.iedFilter;
    if (cmbIed) {
        int idx = cmbIed->findText(iedName);
        if (idx >= 0) cmbIed->setCurrentIndex(idx);
    }
    // 选中 IED 仅是界面过滤操作，不属于通信事件，不写入事件列表
}

void Simu61850Controller::onServerStateChanged(Ported61850Server::ServerState state)
{
    emit serverStateChanged(state);
    // 异步启动完成后再启动 GOOSE；启动失败则清理待启动标记并提示原因
    if (state == Ported61850Server::Running && m_goosePending) {
        startGoose(m_goosePending, m_pendingGooseNetcard);
        m_goosePending = false;
    } else if (state == Ported61850Server::Stopped) {
        m_goosePending = false;
        // 启动失败的弹窗统一由 onStart → waitForServerReady 在进度条关闭后
        // 处理（m_lastStartError），避免嵌套在启动进度条内弹出
    }
    // 服务停止后客户端连接全部失效：清空映射并刷新 IED 树为"停止"
    if (state == Ported61850Server::Stopped) {
        if (m_autoTimer)
            m_autoTimer->stop();
        m_autoRow = -1;
        m_autoTick = 0;
        m_clientAssociations.clear();
        m_clientReportControls.clear();
        m_clientSubmittedReportCounts.clear();
        m_clientLastReportTimes.clear();
        m_pendingReportControlEnabledCount = 0;
        m_pendingReportControlDisabledCount = 0;
        m_activeGiReports.clear();
        emit clientCountChanged(0);
        emit reportReadinessChanged();
    }
    updateStatusBar();
    updateStatsBar();
    // 清理停止态资源后再刷新按钮，避免自动模拟停止按钮残留为可用。
    updateActionButtons();
    updateIedTreeStatus();
    updateClientSessionTable();
}

void Simu61850Controller::onAssociationConnected(
    const PowerComm::Iec61850::AssociationInfo &association)
{
    // 日志由协议门面统一输出；此处按稳定 ID 维护 association，避免同一远端
    // 在 A/B 网建立多条连接时断开错删。
    if (association.associationId != 0)
        m_clientAssociations.insert(association.associationId, association);
    emit clientCountChanged(clientCount());
    emit reportReadinessChanged();
    updateStatusBar();
    updateActionButtons();
    updateIedTreeStatus();
    updateStatsBar();
    updateClientSessionTable();
}

void Simu61850Controller::onAssociationDisconnected(
    const PowerComm::Iec61850::AssociationInfo &association)
{
    m_clientAssociations.remove(association.associationId);
    m_clientReportControls.remove(association.associationId);
    m_clientSubmittedReportCounts.remove(association.associationId);
    m_clientLastReportTimes.remove(association.associationId);
    emit clientCountChanged(clientCount());
    emit reportReadinessChanged();
    updateStatusBar();
    if (!hasActiveReceiver() && m_autoTimer && m_autoTimer->isActive()) {
        m_autoTimer->stop();
        m_autoRow = -1;
        m_autoTick = 0;
        appendEvent("接收方已断开，自动模拟已停止");
    }
    updateActionButtons();
    updateIedTreeStatus();
    updateStatsBar();
    updateClientSessionTable();
}

void Simu61850Controller::onReportControlStateChanged(
    const PowerComm::Iec61850::ReportControlState &state)
{
    const quint64 associationId = state.association.associationId;
    if (!m_clientAssociations.contains(associationId))
        return;
    QSet<QString> &reportControls = m_clientReportControls[associationId];
    if (state.reportEnabled)
        reportControls.insert(state.reportReference);
    else
        reportControls.remove(state.reportReference);
    if (reportControls.isEmpty())
        m_clientReportControls.remove(associationId);
    if (state.reportEnabled)
        ++m_pendingReportControlEnabledCount;
    else
        ++m_pendingReportControlDisabledCount;
    // Client 建连时可能连续启用大量 RCB。RCB 状态不影响 IED 连通性，
    // 因此仅合并刷新会话表、统计和一条摘要日志，避免逐条重绘/滚动 UI。
    scheduleClientSessionTableRefresh();
}

void Simu61850Controller::onReportSubmitted(
    const PowerComm::Iec61850::ReportDispatchInfo &dispatch)
{
    const quint64 associationId = dispatch.association.associationId;
    if (!m_clientAssociations.contains(associationId))
        return;
    ++m_clientSubmittedReportCounts[associationId];
    m_clientLastReportTimes.insert(associationId, dispatch.submittedAt);
    // 报告频率可能很高，仅批量更新汇总和表格，不逐条添加业务事件。
    scheduleClientSessionTableRefresh();
}

void Simu61850Controller::onGeneralInterrogationStarted(const QString &reportReference,
                                                        int itemCount)
{
    m_activeGiReports.insert(reportReference);
    appendEvent(QStringLiteral("总召下发开始：%1，%2 个数据项")
                    .arg(reportReference).arg(itemCount));
}

void Simu61850Controller::onGeneralInterrogationFinished(const QString &reportReference,
                                                         int segmentCount, int itemCount,
                                                         qint64 elapsedMs)
{
    m_activeGiReports.remove(reportReference);
    appendEvent(QStringLiteral("总召下发完成：%1，%2 个分段、%3 个数据项，耗时 %4 ms")
                    .arg(reportReference).arg(segmentCount).arg(itemCount).arg(elapsedMs));
}

void Simu61850Controller::onReportSent(const QString &ied, const QString &ref)
{
    Q_UNUSED(ied);
    Q_UNUSED(ref);
    // 高频 Report 只更新计数，手动操作已有摘要日志，避免自动模拟刷爆 UI。
    updateStatsBar();
}

void Simu61850Controller::onMmsWriteRequested(const QString &p6Ref, const QVariant &value)
{
    // MMS 工作线程投递过来的写/遥控落地请求：在主线程落地点表，
    // 再回写 P6 模型触发 RCB 报告（避免跨线程读写模型导致数据竞争）
    if (!m_model || !m_server)
        return;
    const int row = m_model->findRowByP6Ref(p6Ref);
    if (row < 0) {
        // 点表按 DataSet/ReportControl/ExtRef 导入，定值类点（如 VRtg$setMag$f）
        // 未接入任何数据集时不在点表中。协议栈 Write 成功（MMS_DA_OK）时 P6
        // 模型已由协议栈更新，这里不再重复 SetValue（避免二次数据变化通知）；
        // 照发 mmsWriteReceived 供对点引擎做下行验证
        appendEvent(QString("MMS Write 点表未收录该点（定值/非数据集点）: %1").arg(p6Ref));
        emit mmsWriteReceived(p6Ref, value);
        return;
    }
    const Simu61850Point &pt = m_model->pointAt(row);
    const QString ref = pt.reference;
    if (pt.pointType == PointType::YX || pt.pointType == PointType::YK) {   // 遥信/遥控 bool 落地
        bool b = value.toBool();
        if (!value.canConvert<bool>() && value.canConvert<int>())
            b = value.toInt() != 0;
        m_model->setYXValue(row, b);
    } else if (pt.pointType == PointType::YC || pt.pointType == PointType::YT) {   // 遥测/遥调 double 落地
        m_model->setYCSimValue(row, value.toDouble());
    } else {
        m_model->setCurrentValue(row, value);
    }
    // 供自动对点引擎下行验证（替代原服务器线程内的直接转发）
    emit mmsWriteReceived(ref, value);
    appendEvent(QString("MMS Write %1 = %2").arg(ref, value.toString()));

    // 主站落地（遥控/遥调等）后定位并选中点表对应行，便于直观查看
    highlightPointRow(row);
}

void Simu61850Controller::highlightPointRow(int modelRow)
{
    if (!m_model || !m_proxy || !m_view.points)
        return;

    const QModelIndex srcIdx = m_model->index(modelRow, 0);
    QModelIndex proxyIdx = m_proxy->mapFromSource(srcIdx);

    // 该行被过滤隐藏时，先重置 IED/类型/FC/搜索过滤保证行可见
    if (!proxyIdx.isValid()) {
        if (m_view.iedFilter)   m_view.iedFilter->setCurrentIndex(0);   // 全部
        if (m_view.typeFilter)  m_view.typeFilter->setCurrentIndex(0);   // 全部
        if (m_view.fcFilter)    m_view.fcFilter->setCurrentIndex(0);     // 全部
        if (m_view.search) m_view.search->clear();
        proxyIdx = m_proxy->mapFromSource(srcIdx);
        if (!proxyIdx.isValid())
            return;
    }

    // 选中该行并滚动到视口中央
    if (m_view.points->selectionModel()) {
        m_view.points->selectionModel()->setCurrentIndex(
            proxyIdx, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    }
    m_view.points->scrollTo(proxyIdx, QAbstractItemView::PositionAtCenter);
}

void Simu61850Controller::onPointChanged(const QString &ied, const QString &ref,
                                         const QVariant &value, quint8 quality,
                                         const QDateTime &timestamp)
{
    // 数据变化 → 更新 P6/触发 Report。手动操作由调用入口记录摘要；
    // 自动模拟和批量复位不逐点写 UI 日志，避免高频刷新主线程。
    if (m_server && m_server->isRunning()) {
        const bool updated = m_server->updateData(ied, ref, value, quality, timestamp);
        if (m_forwardUpdateInProgress)
            m_forwardUpdateSucceeded = updated;
    }
    // GOOSE 发布（仅当该点属于某个 GOOSE 数据集时才会触发变位报文）
    if (m_gooseRunning && m_goose) {
        QMetaObject::invokeMethod(m_goose, "onPointChanged", Qt::QueuedConnection,
                                  Q_ARG(QString, ied), Q_ARG(QString, ref),
                                  Q_ARG(QVariant, value), Q_ARG(quint8, quality));
    }
}

void Simu61850Controller::onAutoStart()
{
    auto *rbPeriodic = m_view.periodic;
    auto *rbRandom = m_view.random;
    auto *rbSine = m_view.sine;
    auto *lePeriod = m_view.period;
    auto *leStep = m_view.step;
    auto *leMin = m_view.minimum;
    auto *leMax = m_view.maximum;

    if (!m_model || !m_proxy) return;

    // 检查服务是否运行
    if (!m_server || !m_server->isRunning()) {
        QMessageBox::information(m_window, "自动模拟", "请先启动61850服务！");
        return;
    }
    // 无客户端且 GOOSE 未运行时，自动模拟周期 Report 无接收方
    if (!hasActiveReceiver()) {
        QMessageBox::information(m_window, "自动模拟",
            "暂无客户端连接（GOOSE 未运行），自动模拟无接收方！");
        return;
    }

    bool autoMode = (rbPeriodic && rbPeriodic->isChecked()) ||
                    (rbRandom && rbRandom->isChecked()) ||
                    (rbSine && rbSine->isChecked());
    if (!autoMode) {
        QMessageBox::information(m_window, "自动模拟", "请先选择自动模拟模式（周期/随机/正弦）！");
        return;
    }

    // 获取当前选中的行
    auto *tableView = m_view.points;
    if (!tableView || !tableView->selectionModel()) return;
    QModelIndexList sel = tableView->selectionModel()->selectedRows();
    if (sel.isEmpty()) {
        QMessageBox::information(m_window, "自动模拟", "请先在表格中选择一个遥测点！");
        return;
    }

    int sourceRow = m_proxy->mapToSource(sel.first()).row();
    const auto &pt = m_model->pointAt(sourceRow);
    if (pt.pointType != PointType::YC) {
        QMessageBox::information(m_window, "自动模拟", "请选择遥测点！");
        return;
    }
    if (!isPointOperable(sourceRow)) {
        QMessageBox::information(m_window, "自动模拟",
            QString("IED %1 未连接，且该点不属于运行中的 GOOSE DataSet。").arg(pt.iedName));
        return;
    }

    m_autoRow = sourceRow;
    m_autoTick = 0;

    // 校验参数，防止空字符串或非法值
    m_autoStep = (leStep && !leStep->text().isEmpty()) ? leStep->text().toDouble() : 1.0;
    m_autoMin  = (leMin  && !leMin->text().isEmpty())  ? leMin->text().toDouble()  : 0.0;
    m_autoMax  = (leMax  && !leMax->text().isEmpty())  ? leMax->text().toDouble()  : 300.0;
    if (m_autoMin >= m_autoMax) m_autoMax = m_autoMin + 1.0;
    if (qFuzzyIsNull(m_autoStep)) m_autoStep = 1.0;

    int period = 1000;
    if (lePeriod && !lePeriod->text().isEmpty()) period = lePeriod->text().toInt();
    if (period <= 0) period = 1000;
    m_autoTimer->setInterval(period);
    m_autoTimer->start();

    if (m_view.autoStop) m_view.autoStop->setEnabled(true);

    appendEvent(QString("开始自动模拟: %1").arg(pt.reference));
}

void Simu61850Controller::onAutoStop()
{
    if (m_autoTimer && m_autoTimer->isActive())
        m_autoTimer->stop();
    m_autoRow = -1;
    m_autoTick = 0;
    if (m_view.autoStop) m_view.autoStop->setEnabled(false);
    appendEvent("停止自动模拟");
}

void Simu61850Controller::onAutoTick()
{
    if (m_autoRow < 0 || !m_model) return;

    // 校验行号有效性
    if (m_autoRow >= m_model->pointCount()) {
        m_autoTimer->stop();
        m_autoRow = -1;
        return;
    }
    // 目标 IED 可能在其他客户端仍在线时单独断开；必须按目标点复核，
    // 不能只依赖全局“仍有接收方”。
    if (!isPointOperable(m_autoRow)) {
        m_autoTimer->stop();
        const QString ref = m_model->pointAt(m_autoRow).reference;
        m_autoRow = -1;
        m_autoTick = 0;
        updateActionButtons();
        appendEvent(QString("目标点接收方已断开，自动模拟已停止: %1").arg(ref));
        return;
    }

    auto *rbRandom = m_view.random;
    auto *rbSine = m_view.sine;

    double cur = m_model->pointAt(m_autoRow).currentValue.toDouble();
    double next = cur;

    if (rbRandom && rbRandom->isChecked()) {
        // 随机变化
        double range = m_autoMax - m_autoMin;
        next = m_autoMin + QRandomGenerator::global()->generateDouble() * range;
    } else if (rbSine && rbSine->isChecked()) {
        // 正弦变化
        double mid = (m_autoMax + m_autoMin) / 2.0;
        double amp = (m_autoMax - m_autoMin) / 2.0;
        next = mid + amp * qSin(m_autoTick * 0.1);
        m_autoTick++;
    } else {
        // 周期递增/递减
        next = cur + m_autoStep;
        if (next > m_autoMax) next = m_autoMin;
        if (next < m_autoMin) next = m_autoMax;
    }

    m_model->setYCSimValue(m_autoRow, next);
}

void Simu61850Controller::onResetAllYX()
{
    if (m_model) {
        // Model 的 onlyRunning 只能表达 MMS 在线状态；GOOSE 需逐点判断 DataSet，
        // 因此在控制器按统一操作资格执行，避免修改无真实接收方的点。
        int resetCount = 0;
        for (int row = 0; row < m_model->pointCount(); ++row) {
            const auto &point = m_model->pointAt(row);
            if (point.pointType == PointType::YX && isPointOperable(row)) {
                m_model->setYXValue(row, false);
                ++resetCount;
            }
        }
        appendEvent(QString("全部遥信复位（%1 点）").arg(resetCount));
    }
}

void Simu61850Controller::onResetAllValues()
{
    if (m_model) {
        int resetCount = 0;
        for (int row = 0; row < m_model->pointCount(); ++row) {
            const auto &point = m_model->pointAt(row);
            if (!isPointOperable(row))
                continue;
            if (point.pointType == PointType::YX || point.pointType == PointType::YK)
                m_model->setYXValue(row, false);
            else if (point.pointType == PointType::YC || point.pointType == PointType::YT)
                m_model->setYCSimValue(row, 0.0);
            ++resetCount;
        }
        appendEvent(QString("全部恢复默认值（%1 点）").arg(resetCount));
    }
}

void Simu61850Controller::startGoose(bool gooseEnabled, const QString &netcard)
{
    // 重入保护：GOOSE 正在运行时直接忽略，避免重复创建引擎/重复打开原始套接字
    if (m_goose) {
        if (m_gooseRunning) {
            appendEvent("GOOSE: 已在运行，忽略重复启动");
            return;
        }
        // 引擎对象仍存活但底层套接字已失效（如网卡变更/raw socket 失败）：
        // 先完整清理旧引擎，防止重建时残留泄漏
        stopGoose();
        if (m_goose) {
            appendEvent("GOOSE: 旧引擎仍在清理，暂不重复启动");
            return;
        }
    }
    if (!gooseEnabled) {
        appendEvent("GOOSE: 协议配置未启用 GOOSE，跳过");
        return;
    }
    if (m_scdFile.isEmpty()) {
        appendEvent("GOOSE: 未配置 SCD 文件，跳过");
        return;
    }

    // 解析 SCD，取 GOOSE 控制块与通信配置；
    // SCD 文件未变化时复用上次解析结果，避免重复 DOM 解析
    QVector<GseControl> gcb;
    CommunicationInfo comm;
    if (m_cachedScdFile == m_scdFile) {
        gcb = m_cachedGcb;
        comm = m_cachedComm;
    } else {
        ScdParser parser;
        if (!parser.parse(m_scdFile)) {
            appendEvent("GOOSE: SCD 解析失败，跳过");
            return;
        }
        gcb = parser.gseControls();
        comm = parser.communication();
        // 缓存本次解析结果（与文件绑定，SCD 变更时下次重新解析）
        m_cachedScdFile = m_scdFile;
        m_cachedGcb = gcb;
        m_cachedComm = comm;
    }
    if (gcb.isEmpty()) {
        appendEvent("GOOSE: SCD 中未发现 GOOSE 控制块，跳过");
        return;
    }

    const auto buildResult = buildGooseChannels(gcb, comm);
    m_gooseChannels = buildResult.channels;
    if (m_gooseChannels.isEmpty()) {
        appendEvent("GOOSE: 无可用 GOOSE 控制块，跳过");
        return;
    }

    const QString srcMac = PowerComm::Iec61850::Goose::interfaceMacAddress(netcard);
    const QString effectiveSrcMac = srcMac.isEmpty()
                                        ? QStringLiteral("02-00-00-00-00-01")   // 本地管理地址，防全零源 MAC
                                        : srcMac;

    auto *engine = new GooseEngine;
    auto *thread = new QThread(this);
    engine->moveToThread(thread);
    connect(thread, &QThread::finished, engine, &QObject::deleteLater);
    connect(thread, &QThread::finished, this, [this, engine, thread]() {
        // 停止超时后线程可能稍后自行退出；届时补做指针和线程对象清理。
        if (m_goose == engine)
            m_goose = nullptr;
        if (m_gooseThread == thread)
            m_gooseThread = nullptr;
        thread->deleteLater();
        updateActionButtons();
        updateStatsBar();
    });
    connect(engine, &GooseEngine::errorOccurred, this, [this](const PowerComm::Error &error) {
        appendEvent("GOOSE错误: " + error.message);
        // 套接字运行期错误后不能继续把页面维持在“可发布”状态。
        // 排队停止，避免在协议错误回调栈内直接销毁引擎。
        QTimer::singleShot(0, this, [this]() { stopGoose(); });
    });
    connect(engine, &GooseEngine::published, this, [this](const QString &ref) {
        Q_UNUSED(ref);
        ++m_goosePublishedCount;
        // published 包含周期心跳，不能逐帧写事件列表；统计栏按批次刷新。
        if ((m_goosePublishedCount % 10U) == 0U)
            updateStatsBar();
    });
    connect(engine, &GooseEngine::pduReceived, this, [this](const GoosePdu &pdu) {
        ++m_gooseReceivedCount;
        // 仅当 stNum 变化（数据变位/新会话）时记日志；同 stNum 的周期性重发（心跳）不刷屏
        const quint32 last = m_gooseLastStNum.value(pdu.gocbRef);
        if (pdu.stNum != last) {
            m_gooseLastStNum.insert(pdu.gocbRef, pdu.stNum);
            appendEvent(QString("GOOSE接收: %1 stNum=%2 sqNum=%3 数据集=%4 条目=%5")
                            .arg(pdu.gocbRef).arg(pdu.stNum).arg(pdu.sqNum)
                            .arg(pdu.datSet).arg(pdu.numDatSetEntries));
            updateStatsBar();
        } else if ((m_gooseReceivedCount % 10U) == 0U) {
            updateStatsBar();
        }
    });

    m_goose = engine;
    m_gooseThread = thread;
    m_goosePublishedCount = 0;
    m_gooseReceivedCount = 0;
    const auto channels = m_gooseChannels;
    const auto warnings = buildResult.warnings;
    connect(thread, &QThread::started, engine,
            [this, engine, netcard, effectiveSrcMac, channels, warnings]() {
        const PowerComm::Status status = engine->start(netcard, effectiveSrcMac, channels);
        QMetaObject::invokeMethod(this, [this, engine, status, netcard, channels, warnings]() {
            // 停止/重启可能先于异步启动结果返回；丢弃已失效引擎的迟到回调。
            if (m_goose != engine)
                return;
            if (!status) {
                appendEvent("GOOSE: 启动失败 - " + status.error().message);
                stopGoose();
                return;
            }
            m_gooseRunning = true;
            // Publisher 初始 DataSet 值为空；启动成功后立即用页面当前值完成初始化，
            // 避免后续心跳长期携带空 QVariant。仅投递实际属于 GOOSE DataSet 的点。
            int initializedPoints = 0;
            if (m_model) {
                for (int row = 0; row < m_model->pointCount(); ++row) {
                    const auto &point = m_model->pointAt(row);
                    if (!isGoosePoint(point.reference))
                        continue;
                    QMetaObject::invokeMethod(engine, "onPointChanged", Qt::QueuedConnection,
                                              Q_ARG(QString, point.iedName),
                                              Q_ARG(QString, point.reference),
                                              Q_ARG(QVariant, point.currentValue),
                                              Q_ARG(quint8, point.quality));
                    ++initializedPoints;
                }
            }
            for (const PowerComm::Error &warning : warnings)
                appendEvent("GOOSE: " + warning.message);
            appendEvent(QString("GOOSE: 已启动，%1 个控制块，网卡 %2")
                            .arg(channels.size()).arg(netcard));
            appendEvent(QString("GOOSE: 已初始化 %1 个 DataSet 点").arg(initializedPoints));
            updateActionButtons();
            updateStatsBar();
        }, Qt::QueuedConnection);
    });
    thread->start();
}

void Simu61850Controller::stopGoose()
{
    m_gooseRunning = false;
    if (m_goose && m_gooseThread && m_gooseThread->isRunning()) {
        GooseEngine *engine = m_goose;
        QThread *thread = m_gooseThread;
        // 停止动作在所属线程执行，完成后退出事件循环；最多等待 5 秒，
        // 防止原始套接字异常时无限冻结 UI。
        QMetaObject::invokeMethod(engine, [engine, thread]() {
            engine->stop();
            thread->quit();
        }, Qt::QueuedConnection);
        if (!thread->wait(5000)) {
            appendEvent("GOOSE: 停止超时，后台线程仍在清理");
            updateActionButtons();
            updateStatsBar();
            return;
        }
    }
    m_goose = nullptr;
    if (m_gooseThread)
        m_gooseThread->deleteLater();
    m_gooseThread = nullptr;
    m_goosePublishedCount = 0;
    m_gooseReceivedCount = 0;
    m_gooseChannels.clear();
    m_gooseLastStNum.clear();
    updateActionButtons();
}
