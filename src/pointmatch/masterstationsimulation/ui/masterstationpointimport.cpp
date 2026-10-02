#include "masterstationpointimport.h"
#include "pointmatch/masterstationsimulation/store/masterstationpointrepository.h"
#include "projectdata/pointtypes.h"
#include <QSet>

namespace {
void appendPoint(MasterStationPointImportResult &result, QSet<quint64> &keys,
                 int type, qint64 address, const QString &name)
{
    if (!result.error.isEmpty()) return;
    if (type < PointType::YX || type > PointType::YT || address <= 0 || address > 0xffffff) {
        result.error = QStringLiteral("点表含非法 IOA：%1（%2）。").arg(address).arg(name); return;
    }
    const quint32 ioa = quint32(address);
    const quint64 key = (quint64(type) << 32) | ioa;
    if (keys.contains(key)) {
        result.error = QStringLiteral("点表含同类型重复 IOA：%1（%2）。").arg(ioa).arg(name); return;
    }
    if (result.points.size() >= 10000) {
        result.error = QStringLiteral("点表超过 10000 点，请拆分后在数据导入页导入。"); return;
    }
    keys.insert(key); result.points.append({type, ioa, name});
}
}

MasterStationPointImportResult MasterStationPointImport::readProject(const QString &directory)
{
    const auto snapshot = MasterStationPointRepository::read(directory);
    MasterStationPointImportResult result;
    result.error = snapshot.error;
    result.source = snapshot.source;
    QSet<quint64> keys;
    for (const auto &point : snapshot.points)
        appendPoint(result, keys, point.type, point.address, point.name);
    if (result.error.isEmpty() && snapshot.fileType && result.points.isEmpty())
        result.error = QStringLiteral("工程点表中没有可用点位。");
    if (!result.error.isEmpty()) result.points.clear();
    return result;
}
