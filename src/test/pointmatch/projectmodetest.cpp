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

    ok &= require(ProjectMode::normalize(QStringLiteral("unknown"))
                      == QString::fromLatin1(ProjectMode::kStationRemoteCheck),
                  "未知模式必须回退为站内远动校核");

    const auto station = ProjectMode::uiPolicy(QString::fromLatin1(ProjectMode::kStationRemoteCheck));
    ok &= require(station.simulator104 && station.simulator61850
                      && station.localPointMatch && station.backendVerification,
                  "站内模式必须提供完整的本地闭环能力");

    const auto masterSim = ProjectMode::uiPolicy(QString::fromLatin1(ProjectMode::kMasterStationSimulation));
    ok &= require(masterSim.simulator104 && !masterSim.simulator61850
                      && !masterSim.localPointMatch && !masterSim.masterStationPointMatch,
                  "模拟主站模式不能启用装置模拟或外部任务");

    const auto masterStation = ProjectMode::uiPolicy(QString::fromLatin1(ProjectMode::kMasterStationPointMatch));
    ok &= require(!masterStation.simulator104 && masterStation.simulator61850
                      && !masterStation.localPointMatch && !masterStation.backendVerification
                      && masterStation.channel104 && masterStation.channel61850
                      && masterStation.masterStationPointMatch,
                  "正式模式必须保持厂站端执行器职责边界");

    const auto sequenceForwarding = ProjectMode::uiPolicy(
        QString::fromLatin1(ProjectMode::kSequenceForwarding));
    ok &= require(!sequenceForwarding.simulator104 && sequenceForwarding.simulator61850
                      && !sequenceForwarding.localPointMatch
                      && !sequenceForwarding.masterStationPointMatch
                      && sequenceForwarding.channel61850
                      && sequenceForwarding.sequenceForwarding,
                  "顺序转发模式必须只启用 IEC 61850 顺序转发能力");

    return ok ? 0 : 1;
}
