#include "projectdata/pointtypes.h"
#include "simulation/core/simu104mappingpolicy.h"

#include <QCoreApplication>
#include <QDebug>

namespace {

bool require(bool condition, const char *message)
{
    if (!condition)
        qCritical() << message;
    return condition;
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    bool ok = true;

    ok &= require(simu104RcdIoa(PointType::YX, 5) == 5,
                  "遥信应直接使用 RCD 类型内点号");
    ok &= require(simu104RcdIoa(PointType::YC, 5) == 0x4005,
                  "遥测应由 RCD 点号补 0x4000 段");
    ok &= require(simu104RcdIoa(PointType::YK, 5) == 5,
                  "遥控应直接使用 RCD 点号，厂家段偏移由页面配置处理");
    ok &= require(simu104RcdIoa(PointType::YT, 7) == 7,
                  "遥调应直接使用 RCD 点号");
    ok &= require(simu104RcdIoa(PointType::Unknown, 1) == 0,
                  "未知类型不应生成通信地址");
    ok &= require(simu104RcdIoa(PointType::YX, 0) == 0,
                  "非正 RCD 点号不应生成通信地址");

    return ok ? 0 : 1;
}
