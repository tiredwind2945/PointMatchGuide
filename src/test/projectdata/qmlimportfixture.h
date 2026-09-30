#pragma once
#include "projectdata/import/engineeringimporttask.h"
#include "store/metadata/projectstore.h"
#include "store/pointdata/iedstore.h"
#include "store/pointdata/pointtablestore.h"
#include "store/pointdata/mappingstore.h"
#include "store/configuration/pointtableimportconfigstore.h"
#include <QFile>
#include <QSqlQuery>
#include <QSqlError>
#include <QSqlRecord>
#include <QTemporaryDir>
#include <QUuid>
#include <QtTest>
#include <xlsxdocument.h>

namespace {
class ProjectFixture
{
public:
    QTemporaryDir directory;
    QTemporaryDir source;
    QString connection = QUuid::createUuid().toString();
    QSqlDatabase db;
    bool init()
    {
        db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
        db.setDatabaseName(directory.filePath(QStringLiteral("project.db")));
        if (!db.open()) return false;
        ProjectStore projects; projects.setDatabase(db); projects.createTables();
        IedStore ieds; ieds.setDatabase(db); ieds.createTables();
        PointTableStore points; points.setDatabase(db); points.createTables();
        MappingStore mappings; mappings.setDatabase(db); mappings.createTables();
        PointTableImportConfigStore offsets; offsets.setDatabase(db); offsets.createTables();
        return projects.ensureProject(QStringLiteral("导入测试")) == 1;
    }
    ~ProjectFixture()
    {
        db.close(); db = {};
        QSqlDatabase::removeDatabase(connection);
    }
    QString write(const QString &name, const QByteArray &content)
    {
        const QString path = source.filePath(name);
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly) || file.write(content) != content.size()) return {};
        return path;
    }
    QVariantList rows(const QString &sql)
    {
        QVariantList result;
        QSqlQuery query(db);
        if (!query.exec(sql)) {
            QTest::qFail(qPrintable(query.lastError().text()), __FILE__, __LINE__);
            return {};
        }
        while (query.next()) {
            QVariantList row;
            for (int i = 0; i < query.record().count(); ++i) row.append(query.value(i));
            result.append(QVariant(row));
        }
        return result;
    }
    QVariant scalar(const QString &sql)
    {
        const auto result = rows(sql);
        return result.isEmpty() ? QVariant() : result.first().toList().first();
    }
    QString scd()
    {
        QByteArray xml = "<SCL xmlns=\"http://www.iec.ch/61850/2003/SCL\"><Header id=\"test\" version=\"v7\" revision=\"r2\" toolID=\"test-tool\"/>";
        for (int i = 1; i <= 2; ++i) {
            xml += "<IED name=\"IED" + QByteArray::number(i) + "\"><AccessPoint name=\"S1\"><Server><LDevice inst=\"LD0\">"
                   "<LN0 lnClass=\"LLN0\" inst=\"\"><DataSet name=\"ds\"><FCDA ldInst=\"LD0\" lnClass=\"GGIO\" lnInst=\"1\" fc=\"ST\" doName=\"Ind\" daName=\"stVal\"/>"
                   "</DataSet></LN0><LN lnClass=\"GGIO\" inst=\"1\" lnType=\"T\"/></LDevice></Server></AccessPoint></IED>";
        }
        xml += "<DataTypeTemplates><LNodeType id=\"T\" lnClass=\"GGIO\"><DO name=\"Ind\" type=\"SPS\"/></LNodeType>"
               "<DOType id=\"SPS\" cdc=\"SPS\"><DA name=\"stVal\" fc=\"ST\" bType=\"BOOLEAN\"/></DOType></DataTypeTemplates></SCL>";
        return write(QStringLiteral("station.scd"), xml);
    }
    QString rcd()
    {
        return write(QStringLiteral("points.rcd"), QStringLiteral(
            "<!Entity=RCD>\n<遥信转发信息>\n@ sn yxNo reference des alias type negative timeTag priv\n"
            "# 9 7 IED1LD0/GGIO1$ST$Ind$stVal 信号A NULL SinglePoint Positive true NULL\n"
            "# 2 3 IED2LD0/GGIO1$ST$Ind$stVal 信号B NULL SinglePoint Positive true NULL\n</遥信转发信息>\n"
            "<遥测转发信息>\n@ sn ycNo reference des alias type timeTag factor offset threshold priv\n"
            "# 5 20 IED1LD0/MMXU1$MX$A$mag$f 电流 NULL FloatValue true 1 0 0 NULL\n</遥测转发信息>\n"
            "<遥控转发信息>\n@ sn yk_no reference des type overtime controlMode associatedlockpoint associatedlocksate private\n"
            "# 8 30 IED1LD0/CSWI1$CO$Pos 控制 DoublePoint 30000 DirectControl NULL None NULL\n</遥控转发信息>\n"
            "<遥调转发信息>\n@ sn yt_no reference des type factor offset overtime controlMode associatedPoint private\n"
            "# 6 40 IED1LD0/GGIO1$SP$SetMag$f 定值 FloatValue 1 0 5000 DirectControl 20 NULL\n</遥调转发信息>\n").toUtf8());
    }
    QString master()
    {
        const QString path = source.filePath(QStringLiteral("master.xlsx"));
        QXlsx::Document workbook;
        const QStringList sheets{QStringLiteral("遥信"), QStringLiteral("遥测"), QStringLiteral("遥控")};
        for (const auto &sheet : sheets) {
            workbook.addSheet(sheet);
            workbook.write(1, 1, QStringLiteral("点号"));
            workbook.write(1, 2, QStringLiteral("实际信号"));
            workbook.write(2, 1, 1);
            workbook.write(2, 2, sheet + QStringLiteral("信号"));
        }
        return workbook.saveAs(path) ? path : QString();
    }
    bool importScd()
    {
        const auto preview = EngineeringImportTask::prepare(directory.path(), scd(), 1);
        return preview.isValid() && EngineeringImportTask::commit(preview.prepared, {0, 1}, {}).committed;
    }
    QString fileFor(int type) { return type == 1 ? scd() : type == 2 ? rcd() : master(); }
};
}
