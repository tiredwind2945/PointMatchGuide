#include "iec61850networkapplycontroller.h"

#include "app/privilegedsockettransfer.h"
#include "include/networkhelper.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileDevice>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMessageBox>
#include <QProcess>
#include <QRandomGenerator>
#include <QStandardPaths>
#include <QTimer>
#include <QWidget>
#include <memory>

#ifdef Q_OS_WIN
#  include <windows.h>
#  include <shellapi.h>
#endif

struct Iec61850NetworkApplyController::ApplyState
{
    ~ApplyState()
    {
        if (receiver >= 0)
            PrivilegedSocketTransfer::closeReceiver(receiver, socketPath);
    }

    Iec61850NetworkApplyRequest request;
    Completion completion;
    int nextLeg = 0;
    qintptr receiver = -1;
    QString socketPath;
    bool finished = false;
};

Iec61850NetworkApplyController::Iec61850NetworkApplyController(QWidget *window)
    : QObject(window)
    , m_window(window)
{
}

void Iec61850NetworkApplyController::apply(
    const Iec61850NetworkApplyRequest &request, const Completion &completion)
{
    if (request.legs.isEmpty()) {
        if (completion)
            completion(false, -1);
        return;
    }

    auto state = std::make_shared<ApplyState>();
    state->request = request;
    state->completion = completion;
    applyNext(state);
}

void Iec61850NetworkApplyController::applyNext(
    const std::shared_ptr<ApplyState> &state)
{
    if (!state || state->finished)
        return;
    if (state->nextLeg >= state->request.legs.size()) {
        qintptr listenSocket = -1;
        QString socketError;
        if (state->receiver >= 0) {
            listenSocket = PrivilegedSocketTransfer::receiveSocket(
                state->receiver, state->socketPath, &socketError);
            state->receiver = -1;
            state->socketPath.clear();
            if (!socketError.isEmpty()) {
                finish(state, false,
                       QStringLiteral("网络已设置，但特权端口预绑定失败：\n") + socketError);
                return;
            }
        }
        state->finished = true;
        if (state->completion)
            state->completion(true, listenSocket);
        return;
    }

    const Iec61850NetworkApplyLeg leg = state->request.legs.at(state->nextLeg);
    const QString validationError = Iec61850NetworkValidation::validate(leg.network);
    if (!validationError.isEmpty()) {
        finish(state, false, leg.name + QStringLiteral("：") + validationError);
        return;
    }

#ifndef Q_OS_WIN
    const bool finalLeg = state->nextLeg == state->request.legs.size() - 1;
    if (finalLeg && !WISCOM::NETWORK::isRoot()
        && state->request.listenPort < 1024 && state->receiver < 0) {
        state->socketPath = QStandardPaths::writableLocation(
                                QStandardPaths::TempLocation)
            + QStringLiteral("/pmg_61850_listen_")
            + QString::number(QRandomGenerator::global()->generate64(), 16)
            + QStringLiteral(".sock");
        QString error;
        state->receiver = PrivilegedSocketTransfer::createReceiver(
            state->socketPath, &error);
        if (state->receiver < 0) {
            finish(state, false,
                   QStringLiteral("无法准备 61850 特权端口：\n") + error);
            return;
        }
    }
#endif

    if (WISCOM::NETWORK::isRoot()) {
        QString error;
        if (!applyDirect(leg, &error) || !verifyApplied(leg, &error)) {
            finish(state, false, leg.name + QStringLiteral("网络设置失败：\n") + error);
            return;
        }
        ++state->nextLeg;
        applyNext(state);
        return;
    }

    QJsonObject object;
    object[QStringLiteral("netcard")] = leg.network.netcard;
    object[QStringLiteral("ip")] = leg.network.ip;
    object[QStringLiteral("mask")] = leg.network.mask;
    object[QStringLiteral("gateway")] = leg.network.gateway;
#ifdef Q_OS_WIN
    object[QStringLiteral("osId")] = QStringLiteral("windows");
#else
    object[QStringLiteral("osId")] = WISCOM::NETWORK::getOSInfo().id;
#endif
    QJsonArray addresses;
    for (const QString &ip : leg.iedIps)
        addresses.append(ip);
    object[QStringLiteral("iedIPs")] = addresses;
    if (state->receiver >= 0) {
        object[QStringLiteral("listenSocketPath")] = state->socketPath;
        object[QStringLiteral("listenPort")] = state->request.listenPort;
    }

    const QString tempFile = QStandardPaths::writableLocation(
                                 QStandardPaths::TempLocation)
        + QStringLiteral("/pmg_net61850_")
        + QString::number(QRandomGenerator::global()->generate64(), 16)
        + QStringLiteral(".json");
    QFile file(tempFile);
    if (!file.open(QIODevice::WriteOnly)) {
        finish(state, false, QStringLiteral("无法写入临时网络配置文件。"));
        return;
    }
    file.write(QJsonDocument(object).toJson());
    file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    file.close();

#ifdef Q_OS_WIN
    const QString executable = QDir::toNativeSeparators(
        QCoreApplication::applicationFilePath());
    const QString commandLine = QStringLiteral("\"--apply-net-61850\" \"%1\"")
                                    .arg(tempFile);
    const std::wstring executableWide = executable.toStdWString();
    const std::wstring commandWide = commandLine.toStdWString();
    const HINSTANCE result = ShellExecuteW(nullptr, L"runas", executableWide.c_str(),
                                           commandWide.c_str(), nullptr, SW_HIDE);
    if (reinterpret_cast<qintptr>(result) <= 32) {
        QFile::remove(tempFile);
        finish(state, false, QStringLiteral("无法请求管理员权限，网络设置已取消。"));
        return;
    }
    QMessageBox::information(m_window, QStringLiteral("61850设置网络"),
        QStringLiteral("正在应用%1主 IP 和 %2 个 IED 副 IP，请在 UAC 弹窗中点击“是”。")
            .arg(leg.name).arg(leg.iedIps.size()));
    QTimer::singleShot(4000, this, [this, state, leg, tempFile]() {
        QFile::remove(tempFile);
        QString error;
        if (!verifyApplied(leg, &error)) {
            finish(state, false, leg.name + QStringLiteral("网络配置未确认生效：\n") + error);
            return;
        }
        ++state->nextLeg;
        applyNext(state);
    });
#else
    const WISCOM::NETWORK::OsInfo os = WISCOM::NETWORK::getOSInfo();
    if (os.id != QStringLiteral("kylin") && os.id != QStringLiteral("kylin-v10")
        && os.id != QStringLiteral("ubuntu") && os.id != QStringLiteral("linx")) {
        QFile::remove(tempFile);
        finish(state, false,
               QStringLiteral("当前操作系统（%1）不支持自动设置网络。").arg(os.name));
        return;
    }
    auto *process = new QProcess(this);
    connect(process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, [this, process, state, leg, tempFile](int exitCode,
                                                        QProcess::ExitStatus status) {
        const QString detail = WISCOM::NETWORK::tailOfText(
            QString::fromUtf8(process->readAllStandardError()), 800);
        process->deleteLater();
        QFile::remove(tempFile);
        if (status != QProcess::NormalExit || exitCode != 0) {
            const QString error = exitCode == 126
                ? QStringLiteral("管理员认证已取消。")
                : (detail.isEmpty() ? QStringLiteral("提权网络设置失败。") : detail);
            finish(state, false, leg.name + QStringLiteral("网络设置失败：\n") + error);
            return;
        }
        QString error;
        if (!verifyApplied(leg, &error)) {
            finish(state, false, leg.name + QStringLiteral("网络配置未确认生效：\n") + error);
            return;
        }
        ++state->nextLeg;
        applyNext(state);
    });
    connect(process, &QProcess::errorOccurred, this,
            [this, process, state, tempFile](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart)
            return;
        process->deleteLater();
        QFile::remove(tempFile);
        finish(state, false, QStringLiteral("无法启动 pkexec，网络设置已取消。"));
    });
    process->start(QStringLiteral("pkexec"),
        WISCOM::NETWORK::buildPkexecHelperArgs(
            QCoreApplication::applicationFilePath(),
            QStringLiteral("--apply-net-61850"), tempFile));
#endif
}

bool Iec61850NetworkApplyController::applyDirect(
    const Iec61850NetworkApplyLeg &leg, QString *error) const
{
#ifdef Q_OS_WIN
    if (!WISCOM::NETWORK::setNetConfig_Windows(
            leg.network.netcard, leg.network.ip, leg.network.mask,
            leg.network.gateway, error)) {
        return false;
    }
#else
    const WISCOM::NETWORK::OsInfo os = WISCOM::NETWORK::getOSInfo();
    bool primaryApplied = false;
    if (os.id == QStringLiteral("kylin") || os.id == QStringLiteral("kylin-v10")) {
        primaryApplied = WISCOM::NETWORK::setNetConfig_Kylin(
            leg.network.netcard, {leg.network.ip}, leg.network.mask,
            leg.network.gateway, error);
    } else if (os.id == QStringLiteral("ubuntu")) {
        primaryApplied = WISCOM::NETWORK::setNetConfig_Ubuntu(
            leg.network.netcard, leg.network.ip, leg.network.mask,
            leg.network.gateway);
    } else if (os.id == QStringLiteral("linx")) {
        primaryApplied = WISCOM::NETWORK::setNetConfig_Linx(
            leg.network.netcard, {leg.network.ip}, leg.network.mask,
            leg.network.gateway);
    } else if (error) {
        *error = QStringLiteral("不支持的操作系统：%1").arg(os.name);
    }
    if (!primaryApplied)
        return false;
#endif
    return WISCOM::NETWORK::addIedIPs(
        leg.network.netcard, leg.iedIps, error, leg.network.mask);
}

bool Iec61850NetworkApplyController::verifyApplied(
    const Iec61850NetworkApplyLeg &leg, QString *error) const
{
    const WISCOM::NETWORK::NetcardInfo current =
        WISCOM::NETWORK::getNetcardInfoByName(leg.network.netcard);
    if (!current.valid || current.ip != leg.network.ip
        || current.netmask != leg.network.mask) {
        if (error) {
            *error = QStringLiteral("网卡“%1”的主 IP/掩码与填写值不一致。")
                         .arg(leg.network.netcard);
        }
        return false;
    }
    const QStringList missing = WISCOM::NETWORK::missingIpv4Addresses(
        current.ipv4Addresses, leg.iedIps);
    if (!missing.isEmpty()) {
        if (error) {
            *error = QStringLiteral("网卡“%1”缺少 IED 副 IP：\n%2")
                         .arg(leg.network.netcard, missing.join(QStringLiteral("\n")));
        }
        return false;
    }
    return true;
}

void Iec61850NetworkApplyController::finish(
    const std::shared_ptr<ApplyState> &state, bool success, const QString &error)
{
    if (!state || state->finished)
        return;
    state->finished = true;
    if (!success && !error.isEmpty())
        QMessageBox::warning(m_window, QStringLiteral("61850设置网络"), error);
    if (state->completion)
        state->completion(success, -1);
}
