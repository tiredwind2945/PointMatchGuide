#include "simu61850model.h"
#include "store/facade/dbmanager.h"

// 数据库入口单独实现，内存点表与接入状态可以脱离数据库做回归验证。
void Simu61850Model::loadFromDB(int projectId)
{
    QVector<Simu61850Point> points;
    auto scdPoints = DBManager::instance().loadScdPoints(projectId);
    points.reserve(scdPoints.size());
    for (const auto &sp : scdPoints) {
        // 展示遥信/遥测/遥控/遥调（PointType::YX~YT），过滤其他类型点
        if (sp.pointType < PointType::YX || sp.pointType > PointType::YT)
            continue;

        Simu61850Point pt;
        pt.iedName   = sp.iedName;
        pt.lnClass   = sp.lnClass;
        pt.lnInst    = sp.lnInst;
        pt.fc        = sp.fc;
        pt.doName    = sp.doName;
        pt.daName    = sp.daName;
        pt.reference = sp.reference;
        pt.desc      = sp.description;
        pt.cdc       = sp.remark;
        pt.pointType = sp.pointType;
        points.append(pt);
    }

    loadPoints(std::move(points));
}

