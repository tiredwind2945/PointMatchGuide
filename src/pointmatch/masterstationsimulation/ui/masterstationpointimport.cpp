#include "masterstationpointimport.h"
#include "pointmatch/masterstationsimulation/store/masterstationpointrepository.h"
#include "integration/powercomm/dataparsers.h"
#include "projectdata/pointtypes.h"
#include <QFileInfo>
#include <QFile>
#include <QTemporaryDir>
#include <QSet>

namespace {
void appendPoint(MasterStationPointImportResult &result, QSet<quint64> &keys,
                 int type, qint64 address, const QString &name, bool normalize = true)
{
    if (!result.error.isEmpty()) return;
    if (type < PointType::YX || type > PointType::YT || address <= 0 || address > 0xffffff) {
        result.error = QStringLiteral("点表含非法 IOA：%1（%2）。").arg(address).arg(name); return;
    }
    const quint32 ioa = normalize ? normalize104Ioa(type, int(address)) : quint32(address);
    const quint64 key = (quint64(type) << 32) | ioa;
    if (keys.contains(key)) {
        result.error = QStringLiteral("点表含同类型重复 IOA：%1（%2）。").arg(ioa).arg(name); return;
    }
    if (result.points.size() >= 10000) {
        result.error = QStringLiteral("点表超过 10000 点，请拆分后加载。"); return;
    }
    keys.insert(key); result.points.append({type, ioa, name});
}
}

MasterStationPointImportResult MasterStationPointImport::read(const QString &path)
{
    MasterStationPointImportResult result;
    const QFileInfo file(path);
    const QString suffix = file.suffix().toLower();
    if (!file.isFile() || !file.isReadable()) {
        result.error = QStringLiteral("点表不存在或不可读。"); return result;
    }
    if (suffix != "rcd" && suffix != "xlsx" && suffix != "xls") {
        result.error = QStringLiteral("请选择 RCD、XLS 或 XLSX 点表。"); return result;
    }
    constexpr qint64 maximumSize = 64 * 1024 * 1024;
    if (file.size() <= 0 || file.size() > maximumSize) {
        result.error = QStringLiteral("点表不能为空且不得超过 64 MiB。"); return result;
    }
    QTemporaryDir snapshot;
    const QString copy = snapshot.filePath(QStringLiteral("points.") + suffix);
    if (!snapshot.isValid() || !QFile::copy(file.absoluteFilePath(), copy) || QFileInfo(copy).size() > maximumSize) {
        result.error = QStringLiteral("无法创建点表解析副本。"); return result;
    }
    QSet<quint64> keys;
    const auto append = [&](int type, qint64 address, const QString &name) { appendPoint(result, keys, type, address, name); };
    if (suffix == "rcd") {
        RcdParser parser;
        const auto status = parser.parse(copy);
        if (!status.isSuccess()) result.error = status.error().message;
        else {
            for (const auto &p : parser.yxList()) append(PointType::YX, p.yxNo, p.des);
            for (const auto &p : parser.ycList()) append(PointType::YC, p.ycNo, p.des);
            for (const auto &p : parser.ykList()) append(PointType::YK, p.ykNo, p.des);
            for (const auto &p : parser.ytList()) append(PointType::YT, p.ytNo, p.des);
        }
    } else {
        const auto parsed = XlsxParser::parse(copy);
        if (!parsed.isSuccess()) result.error = parsed.error().message;
        else {
            // Preserve the standalone Widgets client's addressing convention.
            for (const auto &p : parsed.value().yxPoints) append(PointType::YX, p.id, p.signalName);
            for (const auto &p : parsed.value().ycPoints) append(PointType::YC, p.id, p.signalName);
            for (const auto &p : parsed.value().ykPoints)
                append(PointType::YK, p.startIoa > 0 ? qint64(p.startIoa) + p.id - 1 : p.id, p.signalName);
        }
    }
    if (result.error.isEmpty() && result.points.isEmpty()) result.error = QStringLiteral("文件中没有可用点位。");
    if (!result.error.isEmpty()) result.points.clear();
    return result;
}

MasterStationPointImportResult MasterStationPointImport::readProject(const QString &directory, int fileType)
{
    const auto snapshot = MasterStationPointRepository::read(directory, fileType);
    MasterStationPointImportResult result;
    result.error = snapshot.error;
    result.source = snapshot.source;
    QSet<quint64> keys;
    for (const auto &point : snapshot.points)
        appendPoint(result, keys, point.type, point.address, point.name, snapshot.fileType == 2);
    if (result.error.isEmpty() && snapshot.fileType && result.points.isEmpty())
        result.error = QStringLiteral("工程点表中没有可用点位。");
    if (!result.error.isEmpty()) result.points.clear();
    return result;
}
