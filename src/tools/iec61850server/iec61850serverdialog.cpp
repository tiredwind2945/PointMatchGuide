#include "iec61850serverdialog.h"
#include "ui_iec61850serverdialog.h"

#include "integration/powercomm/dataparsers.h"
#include "simulation/ui/simu61850controller.h"
#include "ui/controllers/receivernetworkapplycontroller.h"
#include "iec61850networkconfigdialog.h"
#include "platform/network/common/iec61850networkrequestbuilder.h"
#include "platform/network/common/receivernetworkplan.h"

#include <QDir>
#include <QCloseEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>

namespace {

Simu61850View standalone61850View(Ui::Iec61850ServerDialog *ui)
{
    Simu61850View view;
    if (!ui)
        return view;
    // 独立工具使用单个启停按钮；公共 Controller 会按服务状态切换行为与文案。
    view.start = ui->btn_service;
    view.stop = ui->btn_service;
    view.query = ui->btn_query;
    view.refresh = ui->btn_refresh;
    view.resetAll = ui->btn_reset_all;
    view.resetYx = ui->btn_reset_yx;
    view.sendAll = ui->btn_send_all;
    view.autoStart = ui->btn_auto_start;
    view.autoStop = ui->btn_auto_stop;
    view.iedFilter = ui->cmb_ied;
    view.typeFilter = ui->cmb_type;
    view.fcFilter = ui->cmb_fc;
    view.stats = ui->lbl_ied;
    view.status = ui->lbl_status;
    view.iedSearch = ui->le_ied_search;
    view.search = ui->le_search;
    view.period = ui->le_period;
    view.step = ui->le_step;
    view.minimum = ui->le_min;
    view.maximum = ui->le_max;
    view.events = ui->lw_events;
    view.frames = ui->lw_frames;
    view.periodic = ui->rdo_periodic;
    view.random = ui->rdo_random;
    view.sine = ui->rdo_sine;
    view.mainSplitter = ui->sp_main;
    view.bottomSplitter = ui->sp_bottom;
    view.points = ui->table_points;
    view.iedTree = ui->tree_ied;
    return view;
}

} // namespace

Iec61850ServerDialog::Iec61850ServerDialog(QWidget *parent)
    : QDialog(parent)
    , ui(std::make_unique<Ui::Iec61850ServerDialog>())
{
    ui->setupUi(this);
    setWindowFlag(Qt::WindowMaximizeButtonHint, true);
    setSizeGripEnabled(true);

    // 公共统计栏已覆盖这些旧版分散计数；品质操作统一走点表右键菜单。
    ui->lbl_client->hide();
    ui->lbl_report->hide();
    ui->lbl_online->hide();
    ui->chk_bad->hide();

    m_controller = std::make_unique<Simu61850Controller>(
        standalone61850View(ui.get()), this, Simu61850Controller::Mode::Standalone);
    m_networkApplyController =
        std::make_unique<ReceiverNetworkApplyController>(this);
    m_controller->setStandaloneStartHandler(
        [this]() { startWithNetworkConfiguration(); });

    connect(ui->btn_choose_scd, &QPushButton::clicked,
            this, &Iec61850ServerDialog::onChooseScd);
    connect(m_controller.get(), &Simu61850Controller::serverStateChanged,
            this, [this](Ported61850Server::ServerState state) {
        // 服务运行或启动过程中禁止更换 SCD，避免正在加载的模型被替换。
        ui->btn_choose_scd->setEnabled(state == Ported61850Server::Stopped);
    });

    m_controller->init();
}

Iec61850ServerDialog::~Iec61850ServerDialog() = default;

void Iec61850ServerDialog::closeEvent(QCloseEvent *event)
{
    if (m_networkApplyController && m_networkApplyController->isBusy()) {
        QMessageBox::information(this, QStringLiteral("61850设置网络"),
            QStringLiteral("网络正在应用或回滚，请等待操作完成后再关闭窗口。"));
        event->ignore();
        return;
    }
    // 服务运行中直接关闭会在析构里强制停服；先确认避免误操作中断在途连接。
    if (m_controller->isServerRunning() &&
        QMessageBox::question(this, QStringLiteral("退出 61850 服务"),
            QStringLiteral("61850 服务正在运行，关闭窗口将停止服务并断开客户端，是否继续？"),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
        event->ignore();
        return;
    }
    QDialog::closeEvent(event);
}

void Iec61850ServerDialog::onChooseScd()
{
    const QString lastDir = QSettings().value(
        QStringLiteral("LastOpenDir"), QDir::homePath()).toString();
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("选择SCD文件"), lastDir,
        QStringLiteral("SCD文件(*.scd *.xml)"));
    if (path.isEmpty())
        return;

    QVector<IEDInfo> ieds;
    if (!parseScd(path, QStringLiteral("选择SCD"), &ieds))
        return;

    QSettings().setValue(QStringLiteral("LastOpenDir"), QFileInfo(path).absolutePath());
    ui->le_scd_path->setText(path);
    m_currentIeds = ieds;
    // 新 SCD 的 IED 集合可能已变化，首次打开网络弹窗按新文件默认全选。
    m_selectedIedNames.clear();
    m_controller->setStandaloneScd(path, ieds);
}

bool Iec61850ServerDialog::configureNetworkBeforeStart()
{
    if (ui->le_scd_path->text().trimmed().isEmpty() || m_currentIeds.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("61850服务"),
                             QStringLiteral("请先选择并解析有效的 SCD 文件。"));
        return false;
    }

    Iec61850NetworkConfigDialog dialog(this);
    dialog.setInitialSettings(m_networkA, m_networkB,
                              m_useBNetwork, m_dualNetworkEnabled);
    dialog.setIedRows(networkIedRows());
    if (dialog.exec() != QDialog::Accepted)
        return false;

    m_networkA = dialog.networkA();
    m_networkB = dialog.networkB();
    m_useBNetwork = dialog.useBNetwork();
    m_dualNetworkEnabled = dialog.dualNetworkEnabled();
    m_selectedIedNames = dialog.selectedIedNames();
    m_controller->setStandaloneEndpoint(dialog.listenIp(), 102);
    m_controller->setStandaloneSelectedIeds(m_selectedIedNames);
    m_controller->setStandaloneNetworkMode(m_useBNetwork, m_dualNetworkEnabled);
    return true;
}

void Iec61850ServerDialog::startWithNetworkConfiguration()
{
    if (!configureNetworkBeforeStart())
        return;

    // 与主界面共用的请求构建规则：主 IP 取网络设置界面填写值（A/B 各一侧），
    // 所选中 IED 的 A/B 侧服务 IP 分别作为两个网卡的副 IP。
    const Iec61850NetworkApplyRequest request = buildIec61850NetworkApplyRequest(
        m_networkA, m_networkB, m_useBNetwork, m_dualNetworkEnabled,
        networkIedRows());
    ReceiverNetworkPlan plan;
    const QString planError = ReceiverNetworkPlanPolicy::buildServiceOnly(request, &plan);
    if (!planError.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("61850设置网络"), planError);
        return;
    }

    ui->btn_service->setEnabled(false);
    ui->btn_service->setText(QStringLiteral("设置网络中..."));
    m_networkApplyController->apply(plan, {}, 102, true, false,
        [this, plan](bool success, qintptr listenSocket, const QString &detail) {
        ui->btn_service->setEnabled(true);
        ui->btn_service->setText(QStringLiteral("启动服务"));
        if (!success) {
            QMessageBox::warning(this, QStringLiteral("61850设置网络"), detail);
            return;
        }
        QVector<Iec61850NetworkMonitorTarget> monitorTargets;
        for (const ReceiverNetworkLeg &leg : plan.legs)
            monitorTargets.append({leg.name, leg.carrier, leg.addresses.first()});
        m_controller->setNetworkMonitorTargets(monitorTargets);
        m_controller->setExternalListenSocket(listenSocket);
        m_controller->startServer();
    }, QStringLiteral("独立 61850 装置模拟器"), true);
}

QVector<Iec61850IedAddressRow> Iec61850ServerDialog::networkIedRows() const
{
    QVector<Iec61850IedAddressRow> rows;
    rows.reserve(m_currentIeds.size());
    for (const IEDInfo &ied : m_currentIeds) {
        Iec61850IedAddressRow row;
        row.name = ied.name;
        for (const AccessPointInfo &accessPoint : ied.accessPoints) {
            if (row.ipA.isEmpty() && !accessPoint.ip.trimmed().isEmpty())
                row.ipA = accessPoint.ip.trimmed();
            if (row.ipB.isEmpty() && !accessPoint.ipB.trimmed().isEmpty())
                row.ipB = accessPoint.ipB.trimmed();
        }
        row.selected = m_selectedIedNames.isEmpty()
            || m_selectedIedNames.contains(row.name);
        rows.append(row);
    }
    return rows;
}

bool Iec61850ServerDialog::parseScd(const QString &path, const QString &title,
                                    QVector<IEDInfo> *ieds)
{
    if (!ieds || path.isEmpty() || !QFileInfo::exists(path)) {
        QMessageBox::warning(this, title,
                             QStringLiteral("请先选择有效的 SCD 文件。"));
        return false;
    }
    ScdParser parser;
    if (!parser.parse(path)) {
        QMessageBox::warning(this, title,
                             QStringLiteral("SCD 文件解析失败，请检查文件格式。"));
        return false;
    }
    *ieds = parser.getIED();
    return true;
}
