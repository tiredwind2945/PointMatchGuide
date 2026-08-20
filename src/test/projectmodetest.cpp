#include "projectmode.h"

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
                      == QString::fromLatin1(ProjectMode::kStation),
                  "未知模式必须回退为站内远动校核");

    const auto station = ProjectMode::uiPolicy(QString::fromLatin1(ProjectMode::kStation));
    ok &= require(station.simulator104 && station.simulator61850
                      && station.localPointMatch && station.backendVerification,
                  "站内模式必须提供完整的本地闭环能力");

    const auto masterSim = ProjectMode::uiPolicy(QString::fromLatin1(ProjectMode::kMasterSim));
    ok &= require(masterSim.simulator104 && !masterSim.simulator61850
                      && !masterSim.localPointMatch && !masterSim.formalPointMatch,
                  "模拟主站模式不能启用装置模拟或外部任务");

    const auto formal = ProjectMode::uiPolicy(QString::fromLatin1(ProjectMode::kFormal));
    ok &= require(!formal.simulator104 && formal.simulator61850
                      && !formal.localPointMatch && !formal.backendVerification
                      && formal.channel104 && formal.channel61850
                      && formal.formalPointMatch,
                  "正式模式必须保持厂站端执行器职责边界");

    return ok ? 0 : 1;
}
