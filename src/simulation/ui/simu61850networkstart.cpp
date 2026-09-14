#include "simulation/ui/simu61850controller.h"
#include "simulation/core/simu61850pointbuilder.h"
#include "platform/privilege/privilegedsockettransfer.h"
#include "store/facade/dbmanager.h"
#include "platform/network/common/iec61850dualnetworkpolicy.h"
#include "platform/network/common/iec61850networkvalidation.h"
#include "platform/network/common/networkinterfacequery.h"
#include "simulation/models/simu61850model.h"
#include "simulation/core/iec61850simulationpolicy.h"
#include "logging/logcategories.h"
#include "logging/performancelog.h"

#include <QDialog>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QLabel>
#include <QJsonObject>
#include <QMessageBox>
#include <QNetworkAddressEntry>
#include <QNetworkInterface>
#include <QProgressBar>
#include <QPushButton>
#include <QScopedValueRollback>
#include <QTimer>
#include <QVBoxLayout>

namespace {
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

QVector<Iec61850NetworkInterfaceSnapshot> networkInterfaceSnapshots()
{
    QVector<Iec61850NetworkInterfaceSnapshot> result;
    const auto interfaces = QNetworkInterface::allInterfaces();
    result.reserve(interfaces.size());
    for (const QNetworkInterface &item : interfaces) {
        Iec61850NetworkInterfaceSnapshot snapshot;
        snapshot.names = QStringList{item.name(), item.humanReadableName()};
        snapshot.names.removeDuplicates();
        const auto flags = item.flags();
        snapshot.administrativelyUp = flags.testFlag(QNetworkInterface::IsUp);
        snapshot.carrierRunning = flags.testFlag(QNetworkInterface::IsRunning);
        for (const QNetworkAddressEntry &entry : item.addressEntries()) {
            if (entry.ip().protocol() == QAbstractSocket::IPv4Protocol)
                snapshot.ipv4Addresses.append(entry.ip().toString());
        }
        result.append(snapshot);
    }
    return result;
}
} // namespace

// 服务启停和网络授权入口集中在本文件，便于审查完整生命周期。
void Simu61850Controller::setProjectStartHandler(std::function<void()> handler)
{
    m_projectStartHandler = std::move(handler);
}

void Simu61850Controller::setNetworkMonitorTargets(
    const QVector<Iec61850NetworkMonitorTarget> &targets)
{
    m_networkMonitorTargets = targets;
    m_networkHealth = {};
    m_pendingNetworkHealth = {};
    m_pendingNetworkHealthSamples = 0;
}

QString Simu61850Controller::networkFaultStatus() const
{
    return m_networkHealth.state == Iec61850NetworkHealthState::Degraded
            || m_networkHealth.state == Iec61850NetworkHealthState::Disconnected
        ? m_networkHealth.summary : QString();
}

void Simu61850Controller::startNetworkMonitor()
{
    if (m_networkMonitorTargets.isEmpty())
        return;
    if (!m_networkMonitorTimer) {
        m_networkMonitorTimer = new QTimer(this);
        m_networkMonitorTimer->setInterval(2000);
        connect(m_networkMonitorTimer, &QTimer::timeout,
                this, &Simu61850Controller::pollNetworkHealth);
    }
    // 启动前已做严格回读；这里立即建立运行基线，之后的变化连续两次确认以抗抖。
    applyNetworkHealth(Iec61850NetworkHealthPolicy::evaluate(
        m_networkMonitorTargets, networkInterfaceSnapshots()), true);
    m_networkMonitorTimer->start();
}

void Simu61850Controller::stopNetworkMonitor()
{
    if (m_networkMonitorTimer)
        m_networkMonitorTimer->stop();
    m_networkHealth = {};
    m_pendingNetworkHealth = {};
    m_pendingNetworkHealthSamples = 0;
}

void Simu61850Controller::pollNetworkHealth()
{
    if (!isServerRunning())
        return;
    const Iec61850NetworkHealth sample = Iec61850NetworkHealthPolicy::evaluate(
        m_networkMonitorTargets, networkInterfaceSnapshots());
    if (sample == m_networkHealth) {
        m_pendingNetworkHealth = {};
        m_pendingNetworkHealthSamples = 0;
        return;
    }
    if (sample == m_pendingNetworkHealth) {
        ++m_pendingNetworkHealthSamples;
    } else {
        m_pendingNetworkHealth = sample;
        m_pendingNetworkHealthSamples = 1;
    }
    if (m_pendingNetworkHealthSamples >= 2)
        applyNetworkHealth(sample);
}

void Simu61850Controller::applyNetworkHealth(
    const Iec61850NetworkHealth &health, bool initialSample)
{
    const Iec61850NetworkHealth previous = m_networkHealth;
    m_networkHealth = health;
    m_pendingNetworkHealth = {};
    m_pendingNetworkHealthSamples = 0;
    if (health == previous && !initialSample)
        return;

    const auto stateName = [](Iec61850NetworkHealthState state) {
        switch (state) {
        case Iec61850NetworkHealthState::Unknown: return QStringLiteral("unknown");
        case Iec61850NetworkHealthState::Healthy: return QStringLiteral("healthy");
        case Iec61850NetworkHealthState::Degraded: return QStringLiteral("degraded");
        case Iec61850NetworkHealthState::Disconnected: return QStringLiteral("disconnected");
        }
        return QStringLiteral("unknown");
    };
    const QJsonObject performanceFields{
        {QStringLiteral("server_session"), m_performanceServerSessionId},
        {QStringLiteral("initial_sample"), initialSample},
        {QStringLiteral("state"), stateName(health.state)},
        {QStringLiteral("summary"), health.summary}
    };
    if (health.state == Iec61850NetworkHealthState::Degraded
        || health.state == Iec61850NetworkHealthState::Disconnected) {
        qCWarning(PointMatchGuide::Logging::iec61850PerformanceCategory).noquote()
            << performanceLogEvent(QStringLiteral("network_health_changed"),
                                   performanceFields);
    } else {
        qCInfo(PointMatchGuide::Logging::iec61850PerformanceCategory).noquote()
            << performanceLogEvent(QStringLiteral("network_health_changed"),
                                   performanceFields);
    }

    if (health.state == Iec61850NetworkHealthState::Healthy) {
        if (initialSample)
            appendEvent(QStringLiteral("A/B 网络持续监测已启动：") + health.summary);
        else if (previous.state == Iec61850NetworkHealthState::Degraded
                 || previous.state == Iec61850NetworkHealthState::Disconnected)
            appendEvent(QStringLiteral("A/B 网络已恢复：") + health.summary);
    } else if (health.state == Iec61850NetworkHealthState::Degraded
               || health.state == Iec61850NetworkHealthState::Disconnected) {
        appendEvent(health.summary);
    }
    updateStatusBar();
    emit networkHealthChanged(health.summary,
        health.state == Iec61850NetworkHealthState::Healthy);
}

void Simu61850Controller::startServerAfterNetworkApply()
{
    const QScopedValueRollback<bool> authorization(m_projectNetworkAuthorized, true);
    onStart();
    if (!isServerActive() && m_externalListenSocket >= 0) {
        PrivilegedSocketTransfer::closeReceiver(m_externalListenSocket, {});
        m_externalListenSocket = -1;
    }
}

void Simu61850Controller::updateActionButtons()
{
    const bool running  = m_server && m_server->isRunning();
    const bool starting = m_server && m_server->state() == Ported61850Server::Starting;
    const bool stopping = m_serverStopping || (m_server && m_server->state() == Ported61850Server::Stopping);
    // 变位/赋值/批量发送类操作需存在接收方，避免无连接时空转
    const bool hasReceiver = hasActiveReceiver();

    // 启动按钮：服务未运行/未启动中，且本机监听 IP 已配置。
    if (m_view.start == m_view.stop) {
        m_view.start->setText(stopping ? QStringLiteral("正在停止…") : (running || starting
            ? QStringLiteral("停止61850服务") : QStringLiteral("启动61850服务")));
        m_view.start->setEnabled(!stopping && (running || starting || hasIpConfig()));
    } else {
        if (m_view.start)
            m_view.start->setEnabled(!running && !starting && !stopping && hasIpConfig());
        if (m_view.stop)
            m_view.stop->setEnabled(!stopping && (running || starting));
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

    QVBoxLayout layout(&dlg);
    QLabel label(QString("正在加载 SCD 并启动 61850 服务\n(%1:%2)，请稍候...")
                     .arg(ip).arg(port), &dlg);
    layout.addWidget(&label);
    QProgressBar bar(&dlg);
    bar.setRange(0, 100);
    bar.setValue(0);
    bar.setTextVisible(false);
    layout.addWidget(&bar);

    // 忙指示动画：QSS 下不定进度条（range 0,0）不滚动（样式表不驱动动画），
    // 大 SCD 加载期间看起来像"卡死"。改用定时器驱动的确定进度条（0→100 循环），
    // 保证加载期间界面明确"在动"。
    QTimer anim;
    anim.setInterval(120);
    int phase = 0;
    QObject::connect(&anim, &QTimer::timeout, &dlg, [&bar, &phase]() {
        phase = (phase + 4) % 101;
        bar.setValue(phase);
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
        finishWait(m_server ? m_server->state() : Ported61850Server::Stopped);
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
    if ((!m_server || m_server->state() == Ported61850Server::Stopped)
        && !m_lastStartError.isEmpty()) {
        QMessageBox::warning(m_window, "61850服务", m_lastStartError);
        m_lastStartError.clear();
    }
}

void Simu61850Controller::onStart()
{
    if (m_serverStopping)
        return;
    if (m_mode == Mode::Project && m_projectStartHandler && !m_projectNetworkAuthorized) {
        m_projectStartHandler();
        return;
    }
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
        beginServerPerformanceTrace(m_standaloneIp, m_standalonePort,
                                    enabledIeds.size(), bindings.size());
        const PowerComm::Status status = m_server->startServer(
            m_standaloneIp, m_standalonePort);
        if (!status) {
            failServerPerformanceTrace(status.error().message);
            QMessageBox::warning(m_window, "61850服务", status.error().message);
            releaseServer();
        } else {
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
    reloadClientReadinessConfig(); // 启动不能把多接收方列表重置为两个固定角色。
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
        const NetworkInterfaceInfo nci = NetworkInterfaceQuery::find(card);
        if (!nci.valid) {
            QMessageBox::warning(m_window, "61850服务",
                QString("%1网网卡“%2”尚未就绪，无法启动服务。").arg(leg, card));
            appendEvent(QString("启动失败: %1网网卡 %2 未就绪").arg(leg, card));
            return;
        }
        // 新接线方案不替换网卡原主 IP；检查完整地址集，不能仅比较枚举中的第一个 IP。
        const QString boundError = Iec61850NetworkValidation::validateBoundServiceAddresses(
            configuredIp, expectedAddressesByLeg.value(leg), nci.ipv4Addresses);
        if (!boundError.isEmpty()) {
            const QString error = QStringLiteral("%1网网卡“%2”：%3").arg(leg, card, boundError);
            QMessageBox::warning(m_window, "61850服务", error);
            appendEvent(QStringLiteral("启动失败: ") + error);
            return;
        }
    }
    QVector<Iec61850NetworkMonitorTarget> monitorTargets;
    monitorTargets.reserve(endpoints.size());
    for (const auto &endpoint : endpoints) {
        monitorTargets.append(
            {endpoint.first, endpoint.second.first, endpoint.second.second});
    }
    setNetworkMonitorTargets(monitorTargets);

    if (!ensureServer())
        return;

    // 网卡与主 IP 已验证；监听所有本机地址以同时承载绑定到该网卡的 IED 辅助 IP。
    const QString ip = "0.0.0.0";
    int port = mmsPort > 0 ? mmsPort : 102;

    // 加载点表
    if (projectId > 0 && m_model) {
        loadProjectPoints(projectId);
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
    beginServerPerformanceTrace(ip, port, enabledIeds.size(), bindings.size());
    const PowerComm::Status startStatus = m_server->startServer(ip, port);
    if (!startStatus) {
        failServerPerformanceTrace(startStatus.error().message);
        m_goosePending = false;
        QMessageBox::warning(m_window, "61850服务",
            QString("61850服务启动失败！\n绑定IP: %1  端口: %2\n\n%3")
                .arg(ip).arg(port).arg(startStatus.error().message));
        releaseServer();
    } else {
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
    stopGoose();
    releaseServer();
    updateStatusBar();
    updateStatsBar();
}

bool Simu61850Controller::shutdownAndWait(int timeoutMs)
{
    if (m_autoTimer) m_autoTimer->stop();
    m_autoRow = -1;
    stopGoose();
    // Ported61850Server 在构造时即启动工作线程，因此即使协议尚未监听，
    // 释放前也必须走统一关停流程。
    if (!m_server)
        return true;
    beginServerStopPerformanceTrace(QStringLiteral("shutdown_and_wait"));
    m_clientAssociations.clear();
    const bool completed = m_server->shutdownAndWait(timeoutMs);
    finishServerStopPerformanceTrace(completed);
    return completed;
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
