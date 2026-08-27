#include "iec61850serverdialog.h"
#include "ui_iec61850serverdialog.h"

#include "include/dataparsers.h"
#include "ui/controllers/simu61850controller.h"

#include <QDir>
#include <QCloseEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QTimer>

namespace {

Simu61850View standalone61850View(Ui::Iec61850ServerDialog *ui)
{
    Simu61850View view;
    if (!ui)
        return view;
    view.start = ui->btn_start;
    view.stop = ui->btn_stop;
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

    // 该连接先于 Controller 的启动连接建立，确保点击启动时参数已同步。
    connect(ui->btn_start, &QPushButton::clicked,
            this, &Iec61850ServerDialog::syncStandaloneEndpoint);
    connect(ui->btn_choose_scd, &QPushButton::clicked,
            this, &Iec61850ServerDialog::onChooseScd);
    connect(ui->btn_reload, &QPushButton::clicked,
            this, &Iec61850ServerDialog::onReload);
    connect(m_controller.get(), &Simu61850Controller::serverStateChanged,
            this, [this](Ported61850Server::ServerState state) {
        const bool stopped = state == Ported61850Server::Stopped;
        const bool starting = state == Ported61850Server::Starting;
        ui->btn_choose_scd->setEnabled(stopped);
        ui->le_ip->setEnabled(stopped);
        ui->sp_port->setEnabled(stopped);
        ui->btn_reload->setEnabled(!starting);
        if (state == Ported61850Server::Stopped && m_reloadPending) {
            m_reloadPending = false;
            // 等公共 Controller 完成旧 Stopped 状态的清理，再进入新一轮启动，
            // 避免嵌套事件循环令旧状态覆盖新 Running 状态。
            QTimer::singleShot(0, this,
                               &Iec61850ServerDialog::applyPendingScdAndStart);
        }
    });

    syncStandaloneEndpoint();
    m_controller->init();
}

Iec61850ServerDialog::~Iec61850ServerDialog() = default;

void Iec61850ServerDialog::closeEvent(QCloseEvent *event)
{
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
    ui->lbl_scd_path->setText(path);
    m_controller->setStandaloneScd(path, ieds);
}

void Iec61850ServerDialog::onReload()
{
    const bool running = m_controller->isServerRunning();
    if (running && QMessageBox::question(this, QStringLiteral("重新加载SCD"),
            QStringLiteral("重新加载需要重启 61850 服务，是否继续？"),
            QMessageBox::Yes | QMessageBox::No) != QMessageBox::Yes)
        return;

    const QString path = ui->lbl_scd_path->text().trimmed();
    QVector<IEDInfo> ieds;
    // 先确认磁盘上的 SCD 能成功解析；失败时保留当前运行服务和点表。
    if (!parseScd(path, QStringLiteral("重新加载SCD"), &ieds))
        return;
    m_pendingScdPath = path;
    m_pendingIeds = std::move(ieds);

    if (!running) {
        QTimer::singleShot(0, this,
                           &Iec61850ServerDialog::applyPendingScdAndStart);
        return;
    }
    m_reloadPending = true;
    m_controller->stopServer();
}

void Iec61850ServerDialog::syncStandaloneEndpoint()
{
    m_controller->setStandaloneEndpoint(ui->le_ip->text(),
                                        static_cast<quint16>(ui->sp_port->value()));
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

void Iec61850ServerDialog::applyPendingScdAndStart()
{
    if (m_pendingScdPath.isEmpty())
        return;
    m_controller->setStandaloneScd(m_pendingScdPath, m_pendingIeds);
    m_pendingScdPath.clear();
    m_pendingIeds.clear();
    syncStandaloneEndpoint();
    m_controller->startServer();
}
