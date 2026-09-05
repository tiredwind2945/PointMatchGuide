#include "projectdata/pointtypes.h"
#include "store/facade/dbmanager.h"
#include "projectdata/import/projectmanager.h"
#include "projectdata/import/pendingfileimport.h"
#include "ui/pages/import/importfilestatus.h"
#include "projectdata/import/excelimportworker.h"
#include "projectdata/import/scdwriteworker.h"
#include "projectdata/import/cimeimportworker.h"
#include "ui/pages/import/filecontentdialog.h"
#include "ui/pages/import/importpagewidget.h"
#include "ui/pages/import/importfilerow.h"
#include "ui/controllers/importcontroller.h"
#include "ui/context/projectuicontext.h"
#include "ui/pages/import/importscddialog.h"
#include <QMessageBox>
#include <QThread>
#include <QTimer>
#include <QStandardItem>
#include <QDirIterator>
#include <functional>
#include <QFile>
#include <QFontDatabase>
#include <QHeaderView>
#include <QPlainTextEdit>
#include <QSettings>
#include <QScrollArea>
#include <QScrollBar>
#include <QStackedWidget>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>
#include <algorithm>
#include <limits>
#include "xlsxdocument.h"

namespace {
class ImportProjectContext : public ProjectUiContext
{
public:
    QString m_dir;
    int m_id = 0;
    QString m_scd;
    QString projectMode() const override { return QStringLiteral("station_remote_check"); }
    QString projectDir() const override { return m_dir; }
    int projectId() const override { return m_id; }
    void setProjectId(int id) override { m_id = id; }
    QString scdFile() const override { return m_scd; }
    void setScdFile(const QString &path) override { m_scd = path; }
    QString rcdFile() const override { return {}; }
    void setRcdFile(const QString &) override {}
    QString excelFile() const override { return {}; }
    void setExcelFile(const QString &) override {}
    QString cimeFile() const override { return {}; }
    void setCimeFile(const QString &) override {}
};

// 通过真实对话框的显示事件确认 IED，不访问 Controller 私有状态。
class ScdDialogResponder : public QObject
{
public:
    std::function<void()> m_beforeAccept;
    bool m_selected = false;
    bool eventFilter(QObject *object, QEvent *event) override
    {
        if (event->type() == QEvent::Show) {
            if (auto *dialog = qobject_cast<ImportScdDialog *>(object)) {
                QTimer::singleShot(0, dialog, [this, dialog]() {
                    m_selected = true;
                    m_beforeAccept();
                    dialog->accept();
                });
            } else if (auto *message = qobject_cast<QMessageBox *>(object)) {
                QTimer::singleShot(0, message, &QDialog::accept);
            }
        }
        return QObject::eventFilter(object, event);
    }
};
}

/// 真实 SQLite、Worker 与窗口集成回归；不启动完整产品或协议服务。
class ImportUxTest : public QObject
{
    Q_OBJECT
private slots:
    void init();
    void cleanup();
    void statusPreservesSnapshot();
    void registrationRollback_data();
    void registrationRollback();
    void excelWriteRollback();
    void scdReimportPreservesOtherTables();
    void scdImportRequiresExistingProject_data();
    void scdImportRequiresExistingProject();
    void cimeWriteRollback();
    void rcdDetailsAndSettings();
    void scdAndCimeCounts();
    void emptyAndMissingSource();
    void importPageStates();
    void importPageLayout();
    void importPageTheme();
private:
    bool loadProjectTheme();
    QString writeFile(const QString &name, const QByteArray &data);
    QString currentFile(int type);
    std::unique_ptr<QTemporaryDir> m_dir;
    int m_projectId = 0;
};

void ImportUxTest::init()
{
    QCoreApplication::setOrganizationName(QStringLiteral("PointMatchGuideTests"));
    QCoreApplication::setApplicationName(QStringLiteral("ImportUxTest"));
    // Windows offscreen 平台不枚举系统字体；截图时显式加载系统中文字体。
    if (qEnvironmentVariableIsSet("PMG_IMPORTUX_SCREENSHOT")
        || qEnvironmentVariableIsSet("PMG_IMPORTPAGE_SCREENSHOT")) {
        const auto fontPath = QDir(qEnvironmentVariable("WINDIR")).filePath("Fonts/msyh.ttc");
        const int fontId = QFontDatabase::addApplicationFont(fontPath);
        const auto families = QFontDatabase::applicationFontFamilies(fontId);
        if (!families.isEmpty()) QApplication::setFont(QFont(families.first(), 10));
    }
    m_dir = std::make_unique<QTemporaryDir>();
    QVERIFY(m_dir->isValid());
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_dir->path());
    // openProject 只打开已存在的工程库；新建空库文件模拟工程创建步骤。
    QFile database(m_dir->filePath("project.db"));
    QVERIFY(database.open(QIODevice::WriteOnly));
    database.close();
    QVERIFY(DBManager::instance().openProject(m_dir->path()));
    m_projectId = DBManager::instance().ensureProject(QStringLiteral("导入测试"));
    QVERIFY(m_projectId > 0);
    ProjectManager::instance().setProjectDir(m_dir->path());
}

void ImportUxTest::cleanup()
{
    qApp->setStyleSheet(QString());
    DBManager::instance().closeProject();
    ProjectManager::instance().setProjectDir(QString());
    m_dir.reset();
}

QString ImportUxTest::writeFile(const QString &name, const QByteArray &data)
{
    const auto path = m_dir->filePath(name);
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size()) return {};
    return path;
}

QString ImportUxTest::currentFile(int type)
{
    for (const auto &file : DBManager::instance().getProjectFiles(type))
        if (file.value("is_current").toInt() == 1) return file.value("file_path").toString();
    return {};
}

void ImportUxTest::statusPreservesSnapshot()
{
    ImportFileStatus status;
    QCOMPARE(status.statusText(), QStringLiteral("未导入"));
    status.begin();
    status.finish(QStringLiteral("非法文件"));
    QCOMPARE(status.statusText(), QStringLiteral("导入失败"));
    status.filePath = "old.xlsx"; status.fileName = "old.xlsx";
    status.importTime = "2026-08-31 12:00:00";
    status.pointCounts = {{QStringLiteral("遥信"), 2}, {QStringLiteral("遥测"), 1}};
    status.finish();
    const auto oldDetails = status.detailsText();
    status.begin();
    QCOMPARE(status.statusText(), QStringLiteral("导入中…"));
    QCOMPARE(status.detailsText(), oldDetails);
    status.finish(QStringLiteral("替换失败"));
    QVERIFY(status.statusText().contains(QStringLiteral("保留原文件")));
    QCOMPARE(status.detailsText(), oldDetails);
    status.begin(); status.finish(); // 取消 IED 选择不覆盖成功快照。
    QCOMPARE(status.statusText(), QStringLiteral("已导入"));
    QCOMPARE(status.detailsText(), oldDetails);
    QVERIFY(oldDetails.contains(QStringLiteral("共 3 点")));
}

void ImportUxTest::registrationRollback_data()
{
    QTest::addColumn<int>("type");
    QTest::newRow("master") << int(ProjectManager::FT_POINT);
    QTest::newRow("cime") << int(ProjectManager::FT_CIME);
    QTest::newRow("rcd") << int(ProjectManager::FT_RCD);
}

void ImportUxTest::registrationRollback()
{
    QFETCH(int, type);
    const auto source = writeFile("source.dat", "old");
    QVERIFY(!source.isEmpty());
    {
        PendingFileImport first;
        QVERIFY(first.begin(source, type));
        const auto registration = first.registration();
        QVERIFY(registration.needsRegistration);
        QVERIFY(DBManager::instance().saveProjectFile(
                    registration.fileType, registration.version, registration.fileName,
                    registration.filePath, registration.fileSize, registration.md5) > 0);
        first.commit();
    }
    const auto previous = currentFile(type);
    const auto originalMetadata = DBManager::instance().getProjectFiles(type).first();
    {
        PendingFileImport sameFile;
        QVERIFY(sameFile.begin(previous, type));
        QCOMPARE(sameFile.filePath(), previous);
    }
    QCOMPARE(DBManager::instance().getProjectFiles(type).size(), 1);
    QVERIFY(QFile::exists(previous));
    QString rejected;
    { // 不提交即失败或取消，析构撤销登记和精确副本。
        PendingFileImport replacement;
        QVERIFY(replacement.begin(source, type));
        rejected = replacement.filePath();
        QVERIFY(rejected != previous);
    }
    QCOMPARE(currentFile(type), previous);
    QVERIFY(QFile::exists(previous)); QVERIFY(QFile::exists(source));
    QVERIFY(!QFile::exists(rejected));
    QCOMPARE(DBManager::instance().getProjectFiles(type).size(), 1);
    QCOMPARE(DBManager::instance().getProjectFiles(type).first(), originalMetadata);
    PendingFileImport invalid;
    QVERIFY(!invalid.begin(m_dir->filePath("missing.dat"), type));
    QCOMPARE(currentFile(type), previous);
    DBManager::instance().closeProject();
    QVERIFY(DBManager::instance().openProject(m_dir->path()));
    QCOMPARE(currentFile(type), previous); // 重开工程仍显示原成功版本和导入时间。
}

void ImportUxTest::excelWriteRollback()
{
    auto &db = DBManager::instance();
    QVERIFY(db.saveMasterPoint(m_projectId, 9, "old", "old", PointType::YX, 9, 1) > 0);
    PointTableImportConfig previousConfig;
    previousConfig.fileType = ProjectManager::FT_POINT;
    previousConfig.yxOffset = 3;
    previousConfig.ycOffset = 4;
    previousConfig.ykOffset = 5;
    QVERIFY(db.savePointTableImportConfig(m_projectId, previousConfig));
    const auto invalid = writeFile("invalid.xlsx", "not a workbook");
    bool ok = true;
    ExcelImportWorker failed(m_dir->path(), m_projectId, invalid);
    connect(&failed, &ExcelImportWorker::finished, this, [&](bool success, const QString &, int) { ok = success; });
    failed.process();
    QVERIFY(!ok);
    QCOMPARE(db.loadAllMasterPoints().first().name, QStringLiteral("old"));
    QXlsx::Document workbook;
    QVERIFY(workbook.addSheet(QStringLiteral("遥信表")));
    workbook.write(1, 1, QStringLiteral("遥信点号"));
    workbook.write(1, 2, QStringLiteral("信号名称"));
    workbook.write(2, 1, 1); workbook.write(2, 2, QStringLiteral("new"));
    const auto path = m_dir->filePath("valid.xlsx");
    QVERIFY(workbook.saveAs(path));
    // 注入真实写入失败，验证清旧数据与插新数据可以一起回滚。
    QSqlQuery query(db.projectDb());
    QVERIFY(query.exec("CREATE TRIGGER fail_master BEFORE INSERT ON master_point BEGIN SELECT RAISE(FAIL,'test failure'); END"));
    // 稳定快照的版本登记必须与点表事务同步成功或回滚。
    PendingFileImport pendingWorkbook;
    QVERIFY(pendingWorkbook.begin(path, ProjectManager::FT_POINT));
    const QString stableWorkbook = pendingWorkbook.filePath();
    ExcelImportWorker writer(m_dir->path(), m_projectId, stableWorkbook, 10, 20, 30,
                             pendingWorkbook.registration());
    connect(&writer, &ExcelImportWorker::finished, this, [&](bool success, const QString &, int) { ok = success; });
    writer.process();
    QVERIFY(!ok);
    QVERIFY(currentFile(ProjectManager::FT_POINT).isEmpty());
    QCOMPARE(db.loadAllMasterPoints().size(), 1);
    QCOMPARE(db.loadAllMasterPoints().first().name, QStringLiteral("old"));
    QCOMPARE(db.loadPointTableImportConfig(m_projectId, ProjectManager::FT_POINT).yxOffset, 3);
    QVERIFY(query.exec("DROP TRIGGER fail_master"));
    writer.process();
    QVERIFY(ok);
    pendingWorkbook.commit();
    QCOMPARE(currentFile(ProjectManager::FT_POINT), stableWorkbook);
    QCOMPARE(db.loadAllMasterPoints().first().name, QStringLiteral("new"));
    QCOMPARE(db.loadAllMasterPoints().first().masterPointNo, 11);
    const auto savedConfig = db.loadPointTableImportConfig(m_projectId, ProjectManager::FT_POINT);
    QCOMPARE(savedConfig.yxOffset, 10);
    QCOMPARE(savedConfig.ycOffset, 20);
    QCOMPARE(savedConfig.ykOffset, 30);
    // RCD 使用独立记录并已预留遥调偏移，不与主站点表配置互相覆盖。
    PointTableImportConfig rcdConfig;
    rcdConfig.fileType = ProjectManager::FT_RCD;
    rcdConfig.ytOffset = 40;
    QVERIFY(db.savePointTableImportConfig(m_projectId, rcdConfig));
    QCOMPARE(db.loadPointTableImportConfig(m_projectId, ProjectManager::FT_RCD).ytOffset, 40);
    QCOMPARE(db.loadPointTableImportConfig(m_projectId, ProjectManager::FT_POINT).yxOffset, 10);
    QCOMPARE(db.importedPointCounts(ProjectManager::FT_POINT).value(QStringLiteral("遥信")), qint64(1));

    auto overflowTable = std::make_shared<XlsxPointTable>();
    XlsxPoint overflowPoint;
    overflowPoint.id = std::numeric_limits<int>::max();
    overflowPoint.signalName = QStringLiteral("溢出点");
    overflowTable->yxPoints.append(overflowPoint);
    bool overflowOk = true;
    QString overflowError;
    ExcelImportWorker overflowWorker(
        m_dir->path(), m_projectId, QString(), 1, 0, 0, overflowTable);
    connect(&overflowWorker, &ExcelImportWorker::finished, this,
            [&](bool success, const QString &message, int) {
        overflowOk = success;
        overflowError = message;
    });
    overflowWorker.process();
    QVERIFY(!overflowOk);
    QVERIFY(overflowError.contains(QStringLiteral("超出整数范围")));
    QCOMPARE(db.loadAllMasterPoints().first().name, QStringLiteral("new"));
}

void ImportUxTest::scdImportRequiresExistingProject_data()
{
    QTest::addColumn<int>("state");
    QTest::newRow("valid-project") << 1;
    QTest::newRow("zero-id") << 0;
    QTest::newRow("negative-id") << -1;
    QTest::newRow("database-closed") << -2;
    QTest::newRow("empty-directory") << -3;
}

void ImportUxTest::scdImportRequiresExistingProject()
{
    QFETCH(int, state);
    auto &db = DBManager::instance();
    // 没有工程记录时，旧兜底会在确认 IED 后调用 ensureProject 补建记录。
    if (state == 0 || state == -1) {
        QSqlQuery query(db.projectDb());
        QVERIFY(query.exec("DELETE FROM project"));
    }
    const QString source = writeFile("minimal.scd",
        "<SCL xmlns='http://www.iec.ch/61850/2003/SCL'>"
        "<Header id='test' version='1'/>"
        "<IED name='IED1' manufacturer='test'><AccessPoint name='AP1'>"
        "<Server><LDevice inst='LD0'><LN0 lnClass='LLN0' inst=''/></LDevice>"
        "</Server></AccessPoint></IED></SCL>");
    QVERIFY(!source.isEmpty());
    ImportProjectContext context;
    context.m_dir = m_dir->path();
    context.m_id = m_projectId;
    ImportPageWidget page;
    ImportController controller(ImportView{&page}, &page, &context);
    QSignalSpy finished(&controller, &ImportController::scdImportFinished);
    ScdDialogResponder responder;
    responder.m_beforeAccept = [&]() {
        if (state == 0 || state == -1)
            context.m_id = state;
        else if (state == -2)
            db.closeProject();
        else if (state == -3)
            context.m_dir.clear();
    };
    qApp->installEventFilter(&responder);
    controller.startScdImport(source);
    QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 10000);
    QVERIFY(responder.m_selected);
    QCOMPARE(finished.first().first().toBool(), state == 1);
    // 确保异步 Worker 已退出，再销毁 Controller 和临时工程。
    QTRY_VERIFY_WITH_TIMEOUT(controller.findChildren<QThread *>().isEmpty(), 10000);
    qApp->removeEventFilter(&responder);
    if (!db.isProjectOpen())
        QVERIFY(db.openProject(m_dir->path()));
    QSqlQuery query(db.projectDb());
    QVERIFY(query.exec("SELECT COUNT(*) FROM project"));
    QVERIFY(query.next());
    QCOMPARE(query.value(0).toInt(), (state == 0 || state == -1) ? 0 : 1);
    if (state == 1) {
        QVERIFY(!currentFile(ProjectManager::FT_SCD).isEmpty());
        QVERIFY(!context.scdFile().isEmpty());
    } else {
        QVERIFY(currentFile(ProjectManager::FT_SCD).isEmpty());
        QVERIFY(context.scdFile().isEmpty());
        if (state == 0 || state == -1)
            QCOMPARE(context.projectId(), state);
        // 中止后清理未登记的快照，保留用户源文件。
        QDirIterator snapshots(m_dir->filePath("files/scd"), QDir::Files,
                               QDirIterator::Subdirectories);
        QVERIFY(!snapshots.hasNext());
    }
    QVERIFY(QFile::exists(source));
}

void ImportUxTest::scdReimportPreservesOtherTables()
{
    auto &db = DBManager::instance();
    const QString reference = QStringLiteral("IED1LD0/GGIO1$ST$Ind1$stVal");
    const int rcdId = db.saveRcdPoint(m_projectId, 1, 1, PointType::YX,
        QStringLiteral("RCD点"), {}, {}, reference, 0, false, {});
    QVERIFY(rcdId > 0);
    const int compositeId = db.saveRcdPoint(m_projectId, 2, 2, PointType::YX,
        QStringLiteral("RCD合成点"), {}, {}, QStringLiteral("DST1"), 0, false, {});
    QVERIFY(compositeId > 0);
    QVERIFY(db.saveRcdMergedMember(m_projectId, compositeId, 1, reference, true,
                                   QStringLiteral("子信号")) > 0);
    QVERIFY(db.saveMasterPoint(m_projectId, 1, QStringLiteral("主站点"), {},
                               PointType::YX, 1, 1) > 0);
    QVERIFY(db.saveCimeRecord(QStringLiteral("YX"), QStringLiteral("cime-1"),
        QStringLiteral("CIME点"), QStringLiteral("站/间隔"), {}, {}, {},
        QStringLiteral("md5")) > 0);

    IEDInfo ied;
    ied.name = QStringLiteral("IED1");
    Point point;
    point.iedName = ied.name;
    point.fc = QStringLiteral("ST");
    point.reference = reference;
    point.doName = QStringLiteral("Ind1");
    point.daName = QStringLiteral("stVal");
    ied.points.append(point);

    const QString scdSource = writeFile(QStringLiteral("source.scd"), QByteArray("stable-scd"));
    PendingFileImport pendingScd;
    QVERIFY(pendingScd.begin(scdSource, ProjectManager::FT_SCD));
    const QString stableScd = pendingScd.filePath();
    ScdWriteWorker worker(m_dir->path(), m_projectId, {ied}, pendingScd.registration(),
                          QStringLiteral("2007"), QStringLiteral("1"),
                          QStringLiteral("A"), QStringLiteral("test"));
    QSignalSpy finished(&worker, &ScdWriteWorker::finished);
    worker.process();
    QCOMPARE(finished.count(), 1);
    QVERIFY(finished.first().at(0).toBool());
    pendingScd.commit();
    QCOMPARE(currentFile(ProjectManager::FT_SCD), stableScd);
    const auto scdFiles = db.getProjectFiles(ProjectManager::FT_SCD);
    QCOMPARE(scdFiles.first().value(QStringLiteral("scd_edition")).toString(),
             QStringLiteral("2007"));

    QCOMPARE(db.loadRcdPoints(m_projectId).size(), 2);
    QCOMPARE(db.loadRcdMergedMembers(m_projectId).size(), 1);
    QVERIFY(db.loadRcdMergedMembers(m_projectId).first().selected);
    QCOMPARE(db.loadMasterPoints(m_projectId).size(), 1);
    QCOMPARE(db.loadCimeRecords().size(), 1);
    const auto mappings = db.loadPointMappings(m_projectId);
    QCOMPARE(mappings.size(), 2);
    const auto standard = std::find_if(mappings.cbegin(), mappings.cend(),
        [rcdId](const PointMappingRecord &mapping) { return mapping.rcdPointId == rcdId; });
    QVERIFY(standard != mappings.cend());
    QVERIFY(standard->scdPointId > 0);
    QVERIFY(standard->masterPointId > 0);

    QSqlQuery failure(db.projectDb());
    QVERIFY(failure.exec(QStringLiteral(
        "CREATE TRIGGER fail_scd_point BEFORE INSERT ON scd_point "
        "WHEN NEW.reference='bad' BEGIN SELECT RAISE(FAIL,'test failure'); END")));
    IEDInfo rejectedIed;
    rejectedIed.name = QStringLiteral("IED2");
    Point rejectedPoint;
    rejectedPoint.iedName = rejectedIed.name;
    rejectedPoint.fc = QStringLiteral("ST");
    rejectedPoint.reference = QStringLiteral("bad");
    rejectedPoint.doName = QStringLiteral("Bad");
    rejectedPoint.daName = QStringLiteral("stVal");
    rejectedIed.points.append(rejectedPoint);
    ScdWriteWorker rejected(m_dir->path(), m_projectId, {rejectedIed});
    QSignalSpy rejectedFinished(&rejected, &ScdWriteWorker::finished);
    rejected.process();
    QVERIFY(!rejectedFinished.first().at(0).toBool());
    QCOMPARE(db.loadAllScdPoints().size(), 1);
    QCOMPARE(db.loadAllScdPoints().first().reference, reference);
    QVERIFY(failure.exec(QStringLiteral("DROP TRIGGER fail_scd_point")));

    QVERIFY(failure.exec(QStringLiteral(
        "CREATE TRIGGER fail_mapping BEFORE INSERT ON point_mapping "
        "BEGIN SELECT RAISE(FAIL,'test mapping failure'); END")));
    ScdWriteWorker mappingRejected(m_dir->path(), m_projectId, {ied});
    QSignalSpy mappingFinished(&mappingRejected, &ScdWriteWorker::finished);
    mappingRejected.process();
    QVERIFY(!mappingFinished.first().at(0).toBool());
    QCOMPARE(db.loadAllScdPoints().size(), 1);
    QCOMPARE(db.loadAllScdPoints().first().reference, reference);
    QVERIFY(failure.exec(QStringLiteral("DROP TRIGGER fail_mapping")));
}

void ImportUxTest::cimeWriteRollback()
{
    auto &db = DBManager::instance();
    CimeRecord old;
    old.cimeType = "YX"; old.mrid = "old"; old.name = "old"; old.pathName = "station"; old.fileMd5 = "md5";
    QVERIFY(db.replaceCimeRecords({old}));
    QString error;
    QVERIFY(!db.replaceCimeRecords({}, &error)); QVERIFY(!error.isEmpty());
    CimeRecord good = old, bad = old;
    good.mrid = "new"; bad.mrid = "bad";
    QSqlQuery query(db.projectDb());
    QVERIFY(query.exec("CREATE TRIGGER fail_cime BEFORE INSERT ON cime_records WHEN NEW.mrid='bad' BEGIN SELECT RAISE(FAIL,'test failure'); END"));
    QVERIFY(!db.replaceCimeRecords({good, bad}, &error));
    QCOMPARE(db.loadCimeRecords().size(), 1);
    QCOMPARE(db.loadCimeRecords().first().mrid, QStringLiteral("old"));
    QCOMPARE(db.importedPointCounts(ProjectManager::FT_CIME).value(QStringLiteral("遥信")), qint64(1));
    QVERIFY(db.importedPointCounts(999).isEmpty());

    const QByteArray cime =
        "<Substation::SB>\n"
        "# 1 station-id StationA /Area/StationA\n"
        "</Substation::SB>\n"
        "<FesYX::SB>\n"
        "# 1 point-id x station-id x SignalA 1 0\n"
        "</FesYX::SB>\n";
    const QString cimePath = writeFile(QStringLiteral("valid.cime"), cime);
    PendingFileImport pending;
    QVERIFY(pending.begin(cimePath, ProjectManager::FT_CIME));
    const QString stableCime = pending.filePath();
    CimeImportWorker worker(m_dir->path(), m_projectId, stableCime,
                            pending.registration());
    QSignalSpy finished(&worker, &CimeImportWorker::finished);
    worker.process();
    QVERIFY(finished.first().at(0).toBool());
    pending.commit();
    QCOMPARE(currentFile(ProjectManager::FT_CIME), stableCime);
    QCOMPARE(db.loadCimeRecords().size(), 1);
    QCOMPARE(db.loadCimeRecords().first().mrid, QStringLiteral("point-id"));
}

void ImportUxTest::rcdDetailsAndSettings()
{
    const auto path = writeFile("signals.rcd",
        "<!Entity=RCD>\n<合并计算参与量信息>\n@ sn reference des alias\n"
        "# 1 IED1/LD0$ST$A$stVal A OP1\n</合并计算参与量信息>\n"
        "<合并计算生成量>\n@ sn merge_des data_id alias expression type private\n"
        "# 1 outer DST1 NULL (OP1=1) YX NULL\n</合并计算生成量>\n"
        "<遥信转发信息>\n@ sn yxNo reference des alias type negative timeTag priv\n"
        "# 1 1 DST1 合成遥信 NULL SinglePoint Positive true NULL\n</遥信转发信息>\n");
    auto &db = DBManager::instance();
    const int id = db.saveRcdPoint(m_projectId, 1, 1, PointType::YX, "composite", "", "", "DST1", 0, true, "");
    QVERIFY(id > 0);
    QVERIFY(db.saveRcdMergedMember(m_projectId, id, 1, "IED1/LD0$ST$A$stVal", true) > 0);
    {
        FileContentDialog dialog(FileContentMode::Rcd, nullptr, path);
        QVERIFY(dialog.windowTitle().contains(QStringLiteral("RCD文件内容 — signals.rcd")));
        QVERIFY(dialog.windowFlags().testFlag(Qt::WindowMinimizeButtonHint));
        QVERIFY(dialog.windowFlags().testFlag(Qt::WindowMaximizeButtonHint));
        auto *table = dialog.findChild<QTableWidget *>("table");
        auto *search = dialog.findChild<QLineEdit *>("search");
        auto *summary = dialog.findChild<QLabel *>("summary");
        auto *details = dialog.findChild<QPlainTextEdit *>("txb_rcd_details");
        QVERIFY(details->isReadOnly());
        QTRY_VERIFY(details->toPlainText().contains(QStringLiteral("(OP1=1)")));
        QVERIFY(details->toPlainText().contains(QStringLiteral("顺序转发当前选择")));
        table->setColumnWidth(0, 333);
        search->setText("missing");
        QCOMPARE(summary->text(), QStringLiteral("符合 0 / 总计 1"));
        QVERIFY(details->toPlainText().isEmpty());
        search->clear();
        QCOMPARE(summary->text(), QStringLiteral("符合 1 / 总计 1"));
        QCOMPARE(table->columnWidth(0), 333);
        dialog.resize(1200, 800);
        dialog.show();
        QCoreApplication::processEvents();
        // 可选截图仅用于测试产物，便于检查真实 .ui 布局，不影响用户配置。
        const QString screenshot = qEnvironmentVariable("PMG_IMPORTUX_SCREENSHOT");
        if (!screenshot.isEmpty()) QVERIFY(dialog.grab().save(screenshot));
        dialog.showMaximized();
        QCoreApplication::processEvents();
        dialog.accept();
    }
    FileContentDialog reopened(FileContentMode::Rcd, nullptr, path);
    QCOMPARE(reopened.findChild<QTableWidget *>("table")->columnWidth(0), 333);
    QVERIFY(reopened.isMaximized());
    QCOMPARE(db.loadAllRcdPoints().first().selectedMergedReference, QStringLiteral("IED1/LD0$ST$A$stVal"));
    reopened.reject();
}

void ImportUxTest::scdAndCimeCounts()
{
    auto &db = DBManager::instance();
    const int ied = db.saveIED("IED1", "vendor", "", "AP", "");
    QVERIFY(ied > 0);
    QVERIFY(db.saveScdPoint(m_projectId, ied, "signal", "", PointType::YX, "ST", "LD0", "GGIO", "1", "Ind", "stVal", "IED1/ref", "IED1") > 0);
    FileContentDialog scd(FileContentMode::Scd);
    auto *search = scd.findChild<QLineEdit *>("search");
    search->setText("absent");
    QVERIFY(scd.findChild<QLabel *>("summary")->text().startsWith(QStringLiteral("符合 0 / 当前 IED 1")));
    search->clear();
    QVERIFY(scd.findChild<QLabel *>("summary")->text().startsWith(QStringLiteral("符合 1 / 当前 IED 1")));
    QVERIFY(db.saveCimeRecord("YX", "yx", "yx", "station", "", "", "", "md5") > 0);
    QVERIFY(db.saveCimeRecord("YC", "yc", "yc", "station", "", "", "", "md5") > 0);
    FileContentDialog cime(FileContentMode::Cime);
    cime.findChild<QComboBox *>("typeFilter")->setCurrentText("YX");
    QCOMPARE(cime.findChild<QLabel *>("summary")->text(), QStringLiteral("符合 1 / 总计 2"));
    QCOMPARE(cime.findChild<QTableWidget *>("table")->rowCount(), 1);
}

void ImportUxTest::emptyAndMissingSource()
{
    for (const auto mode : {FileContentMode::Scd, FileContentMode::Master, FileContentMode::Rcd, FileContentMode::Cime}) {
        FileContentDialog dialog(mode, nullptr, m_dir->filePath("missing.rcd"));
        QCOMPARE(dialog.findChild<QTableWidget *>("table")->rowCount(), 0);
        dialog.reject(); // 立即关闭，后台任务不能访问销毁后的窗口。
    }
    auto &db = DBManager::instance();
    const int id = db.saveRcdPoint(m_projectId, 1, 1, PointType::YX, "merged", "", "", "DST1", 0, false, "");
    QVERIFY(db.saveRcdMergedMember(m_projectId, id, 1, "leaf", true) > 0);
    FileContentDialog dialog(FileContentMode::Rcd, nullptr, m_dir->filePath("missing.rcd"));
    auto *details = dialog.findChild<QPlainTextEdit *>("txb_rcd_details");
    QTRY_VERIFY(!details->toPlainText().contains(QStringLiteral("正在读取")));
    QVERIFY(details->toPlainText().contains(QStringLiteral("leaf")));
}

void ImportUxTest::importPageStates()
{
    QVERIFY(loadProjectTheme());
    ImportPageWidget page;
    page.resize(1280, 720);
    page.show();
    ImportFileStatus status;
    auto *row = page.findChild<ImportFileRow *>("row_scd");
    QVERIFY(row);
    auto *badge = row->findChild<QLabel *>("lbl_status");
    auto *stack = row->findChild<QStackedWidget *>("stk_counts");
    page.setFileStatus(1, status, false, false);
    QCOMPARE(badge->text(), QStringLiteral("待导入"));
    QVERIFY(!page.importButton(1)->isEnabled());
    QVERIFY(!page.viewButton(1)->isEnabled());
    page.setFileStatus(1, status, true, false);
    QVERIFY(page.importButton(1)->isEnabled());
    QCOMPARE(stack->currentWidget()->objectName(), QStringLiteral("page_empty"));
    status.begin();
    page.setFileStatus(1, status, true, true);
    QCOMPARE(badge->text(), QStringLiteral("导入中…"));
    QVERIFY(!page.importButton(1)->isEnabled());
    status.finish(QStringLiteral("无法解析文件"));
    page.setFileStatus(1, status, true, false);
    QCOMPARE(badge->text(), QStringLiteral("导入失败"));
    QVERIFY(!page.viewButton(1)->isEnabled());
    // 点数来自上层快照，缺失类型显示 0；非四遥类别保留在总数提示里。
    status.filePath = "example.scd"; status.fileName = "example.scd";
    status.pointCounts = {{QStringLiteral("遥信"), 123456}, {QStringLiteral("其他"), 8}};
    status.finish();
    page.setFileStatus(1, status, true, false);
    QCOMPARE(row->findChild<QLabel *>("lbl_count_yx")->text(), QStringLiteral("123456"));
    QCOMPARE(row->findChild<QLabel *>("lbl_count_yc")->text(), QStringLiteral("0"));
    QCOMPARE(stack->currentWidget()->objectName(), QStringLiteral("page_counts"));
    QVERIFY(page.viewButton(1)->isEnabled());
    QCOMPARE(page.importButton(1)->text().trimmed(), QStringLiteral("重新导入"));
    QSignalSpy importClicked(page.importButton(1), &QPushButton::clicked);
    QSignalSpy viewClicked(page.viewButton(1), &QPushButton::clicked);
    QTest::mouseClick(page.importButton(1), Qt::LeftButton);
    QTest::mouseClick(page.viewButton(1), Qt::LeftButton);
    QCOMPARE(importClicked.count(), 1);
    QCOMPARE(viewClicked.count(), 1);
    status.finish(QStringLiteral("写库失败"));
    page.setFileStatus(1, status, true, false);
    QCOMPARE(badge->property("state").toString(), QStringLiteral("retained"));
    QCOMPARE(row->findChild<QLabel *>("lbl_count_yx")->text(), QStringLiteral("123456"));
    QVERIFY(row->findChild<QLabel *>("lbl_feedback")->toolTip().contains(QStringLiteral("写库失败")));
    QVERIFY(page.viewButton(1)->isEnabled());
    const QString screenshot = qEnvironmentVariable("PMG_IMPORTPAGE_SCREENSHOT");
    status.fileName = QString(80, QChar(0x957F)) + QStringLiteral(".scd");
    status.filePath = QStringLiteral("/project/") + status.fileName;
    page.setFileStatus(1, status, true, false);
    QTest::qWait(50);
    QCOMPARE(row->findChild<QLabel *>("lbl_filename")->toolTip(), status.filePath);
    if (!screenshot.isEmpty())
        QVERIFY(page.grab().save(screenshot + "-retained.png"));
    status.begin();
    for (int type = 1; type <= 4; ++type)
        page.setFileStatus(type, type == 1 ? status : ImportFileStatus{}, true, true);
    QTest::qWait(50);
    for (int type = 1; type <= 4; ++type)
        QCOMPARE(page.importButton(type)->width(), page.viewButton(type)->width());
    if (!screenshot.isEmpty())
        QVERIFY(page.grab().save(screenshot + "-loading.png"));
    // 切换到空工程后不残留旧文件、旧错误或已导入数量。
    page.setFileStatus(1, ImportFileStatus{}, true, false);
    QCOMPARE(badge->text(), QStringLiteral("待导入"));
    QCOMPARE(page.importButton(1)->text().trimmed(), QStringLiteral("导入"));
    QVERIFY(!page.viewButton(1)->isEnabled());
    QVERIFY(!page.importButton(-1));
    page.setFileStatus(999, status, true, false);
}

void ImportUxTest::importPageLayout()
{
    QVERIFY(loadProjectTheme());
    ImportPageWidget page;
    const QList<int> types{1, 2, 4, 3};
    // 仅视觉测试使用参考图样例；产品页由 Controller 提供工程库实际统计。
    const QList<QList<int>> counts{{1280, 640, 48, 16}, {1268, 632, 48, 16}, {1302, 655, 50, 18}};
    for (int i = 0; i < types.size(); ++i) {
        ImportFileStatus status;
        if (i < 3) {
            const QStringList files{QStringLiteral("站点配置.scd"), QStringLiteral("远动配置.rcd"), QStringLiteral("主站点表.xlsx")};
            const QStringList times{"2024-05-20 14:30:22", "2024-05-20 14:28:10", "2024-05-20 14:25:30"};
            status.filePath = QStringLiteral("/project/") + files[i];
            status.fileName = files[i];
            status.importTime = times[i];
            const QStringList names{QStringLiteral("遥信"), QStringLiteral("遥测"), QStringLiteral("遥控"), QStringLiteral("遥调")};
            for (int j = 0; j < 4; ++j) status.pointCounts[names[j]] = counts[i][j];
        }
        page.setFileStatus(types[i], status, true, false);
    }
    const QString screenshot = qEnvironmentVariable("PMG_IMPORTPAGE_SCREENSHOT");
    for (const QSize size : {QSize(1774, 887), QSize(1280, 570), QSize(1280, 720), QSize(920, 620), QSize(720, 480)}) {
        page.resize(size);
        page.show();
        QTest::qWait(50); // 等待视口 Resize 合并更新及其下一轮布局请求。
        auto *area = page.findChild<QScrollArea *>("sa_import");
        const auto rows = page.findChildren<ImportFileRow *>();
        QCOMPARE(rows.size(), 4);
        // 无表头也不留下空白占位；四行仍然共用列宽。
        QVERIFY(!page.findChild<QWidget *>("w_import_header"));
        auto *firstRow = page.findChild<ImportFileRow *>("row_scd");
        QCOMPARE(firstRow->y(), 1);
        const int actionX = firstRow->viewButton()->mapTo(&page, QPoint()).x();
        for (auto *row : rows) {
            const auto *action = row->viewButton();
            const QPoint position = action->mapTo(row, QPoint());
            QVERIFY(position.x() >= 0);
            QVERIFY(position.x() + action->width() <= row->width());
            QCOMPARE(action->mapTo(&page, QPoint()).x(), actionX);
        }
        if (size.width() >= 920) QCOMPARE(area->horizontalScrollBar()->maximum(), 0);
        else QVERIFY(area->horizontalScrollBar()->maximum() > 0);
        if (size.height() >= 570) QCOMPARE(area->verticalScrollBar()->maximum(), 0);
        if (!screenshot.isEmpty())
            QVERIFY(page.grab().save(screenshot + QStringLiteral("-%1.png").arg(size.width())));
    }
}

bool ImportUxTest::loadProjectTheme()
{
    QFile theme(QStringLiteral(PMG_IMPORT_SOURCE_DIR "/resources/qss/qss.qss"));
    if (!theme.open(QIODevice::ReadOnly)) return false;
    qApp->setStyleSheet(QString::fromUtf8(theme.readAll()));
    return true;
}

void ImportUxTest::importPageTheme()
{
    QVERIFY(loadProjectTheme());
    ImportPageWidget page;
    page.resize(1280, 720);
    page.show();
    QTest::qWait(50);
    // 页面背景与现有主工作区一致，不能再次被局部白底样式覆盖。
    QCOMPARE(page.grab().toImage().pixelColor(2, 2), QColor("#222d5a"));
    auto *row = page.findChild<ImportFileRow *>("row_scd");
    QCOMPARE(row->findChild<QLabel *>("lbl_count_yx")->palette().color(QPalette::WindowText), QColor("#f0fcff"));
    auto *badge = row->findChild<QLabel *>("lbl_status");
    ImportFileStatus status;
    page.setFileStatus(1, status, true, false);
    QCOMPARE(badge->palette().color(QPalette::WindowText), QColor("#ffd082"));
    status.begin();
    page.setFileStatus(1, status, true, true);
    QCOMPARE(badge->palette().color(QPalette::WindowText), QColor("#75d8ff"));
    QCOMPARE(page.viewButton(1)->palette().color(QPalette::Disabled, QPalette::ButtonText), QColor("#718bb0"));
    status.finish(QStringLiteral("测试错误"));
    page.setFileStatus(1, status, true, false);
    QCOMPARE(badge->palette().color(QPalette::WindowText), QColor("#ff96a6"));
    status.filePath = "example.scd";
    status.finish();
    page.setFileStatus(1, status, true, false);
    QCOMPARE(badge->palette().color(QPalette::WindowText), QColor("#62e7b2"));
    QVERIFY(!page.viewButton(1)->icon().isNull());
    // 保证局部样式只管理尺寸，不再定义独立配色。
    QFile localStyle(":/import/importpage.qss");
    QVERIFY(localStyle.open(QIODevice::ReadOnly));
    const auto style = localStyle.readAll();
    QVERIFY(!style.contains("color:"));
    QVERIFY(!style.contains("background:"));
}

QTEST_MAIN(ImportUxTest)
#include "importuxtest.moc"
