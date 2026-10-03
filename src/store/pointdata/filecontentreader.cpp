#include "filecontentreader.h"
#include "store/metadata/projectstore.h"
#include "projectdata/pointtypes.h"
#include <QFileInfo>
#include <QDir>
#include <QSqlQuery>
#include <QSqlError>
#include <QUuid>
#include <QSet>
#include <QMap>

namespace {
FileContentSnapshot readSnapshot(QSqlDatabase &db, int fileType)
{
    FileContentSnapshot result;
    ProjectStore projects;
    projects.setDatabase(db);
    const auto files = projects.getProjectFiles(fileType, &result.error);
    if (!result.error.isEmpty()) return result;
    int current = 0;
    for (const auto &file : files) if (file.value("is_current").toBool()) {
        ++current;
        result.file = file;
    }
    if (current != 1) {
        result.error = current == 0 ? QStringLiteral("尚未导入该文件。") : QStringLiteral("存在多个当前文件版本，无法确定点表。");
        return result;
    }
    QString sql;
    int typeColumn = 0;
    if (fileType == 1) {
        result.headers = {"IED", "类型", "Reference", "FC", "LD", "LN", "DO", "DA", "描述"};
        sql = "SELECT ied_name,point_type,reference,fc,ld_inst,ln_class,do_name,da_name,description FROM scd_point ORDER BY ied_name,id";
        typeColumn = 1;
        QSqlQuery ieds(db);
        if (!ieds.exec("SELECT name,manufacturer,description,access_point,ip,ip_b FROM ied ORDER BY name,id")) {
            result.error = ieds.lastError().text(); return result;
        }
        while (ieds.next()) {
            result.ieds.append(ieds.value(0).toString());
            result.iedMetadata.append({{"name",ieds.value(0)}, {"manufacturer",ieds.value(1)},
                {"description",ieds.value(2)}, {"access_point",ieds.value(3)},
                {"ip",ieds.value(4)}, {"ip_b",ieds.value(5)}});
        }
        if (ieds.lastError().isValid()) { result.error = ieds.lastError().text(); return result; }
    } else if (fileType == 2) {
        result.headers = {"点号", "类型", "名称", "描述", "别名", "Reference", "负序", "带时标", "子信号数"};
        sql = "SELECT point_no,point_type,name,description,alias,reference,negative,time_tag,"
              "(SELECT COUNT(*) FROM rcd_merged_member m WHERE m.rcd_point_id=r.id),r.id "
              "FROM rcd_point r ORDER BY point_type,order_index,id";
        typeColumn = 1;
    } else if (fileType == 4) {
        result.headers = {"点号", "名称", "类型", "IOA", "ASDU", "变比", "描述"};
        sql = "SELECT master_point_no,name,point_type,ioa,asdu,ratio,description FROM master_point ORDER BY point_type,master_point_no,id";
        typeColumn = 2;
    } else {
        result.headers = {"mRID", "类型", "名称", "路径", "厂站", "电压等级", "间隔", "P", "Q", "I"};
        sql = "SELECT mrid,cime_type,name,path_name,substation_id,voltage_level_id,bay_id,p_measure,q_measure,i_measure FROM cime_records ORDER BY cime_type,id";
        typeColumn = 1;
    }
    QMap<int, QStringList> members;
    if (fileType == 2) {
        QSqlQuery query(db);
        if (!query.exec("SELECT rcd_point_id,reference,is_selected,description,alias FROM rcd_merged_member ORDER BY rcd_point_id,sequence_no")) {
            result.error = query.lastError().text(); return result;
        }
        while (query.next()) {
            members[query.value(0).toInt()].append(query.value(1).toString()
                + (query.value(2).toBool() ? QStringLiteral(" [当前选择]") : QString())
                + "  " + query.value(3).toString() + "  " + query.value(4).toString());
        }
    }
    QSqlQuery query(db);
    if (!query.exec(sql)) { result.error = query.lastError().text(); return result; }
    QSet<QString> types;
    while (query.next()) {
        FileContentRow row;
        row.type = fileType == 3 ? query.value(typeColumn).toString() : pointTypeName(query.value(typeColumn).toInt());
        for (int column = 0; column < result.headers.size(); ++column) {
            QString value = query.value(column).toString();
            if (column == typeColumn) value = row.type;
            if (fileType == 2 && (column == 6 || column == 7)) value = query.value(column).toBool() ? "是" : "否";
            if (fileType == 4 && (column == 3 || column == 4) && query.value(column).toInt() <= 0) value.clear();
            row.cells.append(value);
        }
        if (fileType == 1) {
            row.ied = row.cells.first();
            if (!row.ied.isEmpty() && !result.ieds.contains(row.ied)) result.ieds.append(row.ied);
        }
        if (fileType == 2) {
            row.reference = query.value(5).toString();
            row.details = members.value(query.value(9).toInt()).join('\n');
        }
        types.insert(row.type);
        result.rows.append(std::move(row));
    }
    if (query.lastError().isValid()) result.error = query.lastError().text();
    result.types = types.values();
    result.types.sort(); result.ieds.removeDuplicates(); result.ieds.sort();
    return result;
}
}
FileContentSnapshot FileContentReader::read(const QString &directory, int fileType)
{
    FileContentSnapshot result;
    const QString path = QDir(directory).filePath("project.db");
    if (directory.isEmpty() || !QFileInfo(path).isFile() || fileType < 1 || fileType > 4) {
        result.error = QStringLiteral("工程路径或文件类型无效。"); return result;
    }
    const QString connection = "file-content-" + QUuid::createUuid().toString();
    {
        auto db = QSqlDatabase::addDatabase("QSQLITE", connection);
        db.setDatabaseName(path);
        db.setConnectOptions("QSQLITE_OPEN_READONLY;QSQLITE_BUSY_TIMEOUT=3000");
        if (!db.open() || !db.transaction()) result.error = db.lastError().text();
        else { result = readSnapshot(db, fileType); db.rollback(); }
        db.close();
    }
    QSqlDatabase::removeDatabase(connection);
    if (!result.error.isEmpty()) { result.rows.clear(); result.ieds.clear(); result.types.clear(); result.iedMetadata.clear(); }
    return result;
}
