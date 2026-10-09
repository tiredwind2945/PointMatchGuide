#include "pointmatch/common/core/projectmode.h"

#include <QCoreApplication>
#include <QDebug>

namespace {

bool require(bool condition, const char *message)
{
    if (!condition)
        qCritical() << message;
    return condition;
}

}  // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    bool ok = true;

    const ProjectMode::UiPolicy defaultPolicy;
    ok &= require(defaultPolicy.max104Channels == 0,
                  "未配置的模式策略不能开放 104 通道");

    ok &= require(ProjectMode::normalize(QStringLiteral("unknown"))
                      == QString::fromLatin1(ProjectMode::kStationRemoteCheck),
                  "未知模式必须回退为站内远动校核");
    ok &= require(ProjectMode::uiPolicy(QStringLiteral("unknown")).max104Channels == 4
                      && ProjectMode::uiPolicy(QString()).max104Channels == 4,
                  "未知或空模式必须保持默认站内模式的四路 104 容量");

    const auto station = ProjectMode::uiPolicy(QString::fromLatin1(ProjectMode::kStationRemoteCheck));
    ok &= require(station.simulator104 && station.simulator61850
                      && station.localPointMatch && station.backendVerification,
                  "站内模式必须提供完整的本地闭环能力");
    ok &= require(station.channel104 && station.max104Channels == 4,
                  "站内模式必须允许最多四台远动机连接");

    const auto masterSim = ProjectMode::uiPolicy(QString::fromLatin1(ProjectMode::kMasterStationSimulation));
    ok &= require(masterSim.simulator104 && !masterSim.simulator61850
                      && !masterSim.localPointMatch && !masterSim.masterStationPointMatch,
                  "模拟主站模式不能启用装置模拟或外部任务");
    ok &= require(masterSim.channel104 && masterSim.max104Channels == 4,
                  "模拟主站模式必须允许最多四台远动机连接");

    const auto masterStation = ProjectMode::uiPolicy(QString::fromLatin1(ProjectMode::kMasterStationPointMatch));
    ok &= require(!masterStation.simulator104 && masterStation.simulator61850
                      && !masterStation.localPointMatch && !masterStation.backendVerification
                      && masterStation.channel104 && masterStation.channel61850
                      && masterStation.masterStationPointMatch,
                  "正式模式必须保持厂站端执行器职责边界");
    ok &= require(masterStation.max104Channels == 1,
                  "主厂站模式必须限制为一个主站对点模块");

    const auto sequenceForwarding = ProjectMode::uiPolicy(
        QString::fromLatin1(ProjectMode::kSequenceForwarding));
    ok &= require(!sequenceForwarding.simulator104 && sequenceForwarding.simulator61850
                      && !sequenceForwarding.localPointMatch
                      && !sequenceForwarding.masterStationPointMatch
                      && sequenceForwarding.channel61850
                      && sequenceForwarding.sequenceForwarding,
                  "顺序转发模式必须只启用 IEC 61850 顺序转发能力");
    ok &= require(!sequenceForwarding.channel104 && sequenceForwarding.max104Channels == 0,
                  "顺序转发模式不能开放 104 通道");

    return ok ? 0 : 1;
}
