#include "store/pointdata/baystore.h"
#include "store/pointdata/bayrepository.h"
#include "store/pointdata/iedstore.h"
#include "store/pointdata/mappingstore.h"
#include "store/pointdata/pointtablestore.h"
#include "store/metadata/projectstore.h"
#include <QDir>
#include <QFile>
#include <QLockFile>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>

class BayStoreTest final : public QObject
{
    Q_OBJECT
private slots:
    void init();
    void cleanup();
    void identitiesAndAssignments();
    void invalidInputAndAtomicReplacement();
    void projectBoundaryAndCascade();
    void explicitAndUniqueMappingInheritance();
    void repositoryUsesCurrentProjectAndLock();
private:
    int master(int number = 1);
    int rcd(int number = 1);
    QTemporaryDir m_directory;
    QSqlDatabase m_db;
    PointTableStore m_points;
    MappingStore m_mappings;
    BayStore m_bays;
};

void BayStoreTest::init()
{
    QVERIFY(m_directory.isValid());
    QFile::remove(m_directory.filePath("project.db"));
    m_db = QSqlDatabase::addDatabase("QSQLITE", "bay-store-test");
    m_db.setDatabaseName(m_directory.filePath("project.db"));
    QVERIFY2(m_db.open(), qPrintable(m_db.lastError().text()));
    QSqlQuery query(m_db); QVERIFY(query.exec("PRAGMA foreign_keys=ON"));
    ProjectStore projects; projects.setDatabase(m_db); projects.createTables();
    QCOMPARE(projects.ensureProject("站", "", "station_remote_check"), 1);
    IedStore ieds; ieds.setDatabase(m_db); QVERIFY(ieds.createTables());
    m_points.setDatabase(m_db); QVERIFY(m_points.createTables());
    m_mappings.setDatabase(m_db); QVERIFY(m_mappings.createTables());
    m_bays.setDatabase(m_db); QVERIFY(m_bays.validateSchema());
}

void BayStoreTest::cleanup()
{
    m_points.setDatabase({}); m_mappings.setDatabase({}); m_bays.setDatabase({});
    m_db.close(); m_db = {}; QSqlDatabase::removeDatabase("bay-store-test");
}

int BayStoreTest::master(int number)
{
    return m_points.saveMasterPoint(1, number, "信号", "", PointType::YX, number, 1);
}

int BayStoreTest::rcd(int number)
{
    return m_points.saveRcdPoint(1, number, number, PointType::YX, "同名信号", "", "", "IED/LD.Pos.stVal", 0, true, "");
}

void BayStoreTest::identitiesAndAssignments()
{
    QString error;
    const int first = m_bays.saveBay(1, "110kV 一号线", &error);
    QVERIFY2(first > 0, qPrintable(error));
    QCOMPARE(m_bays.saveBay(1, "110kV 一号线", &error), first);
    const int second = m_bays.saveBay(1, "220kV 一号线", &error);
    QVERIFY(second > 0 && second != first);
    QCOMPARE(m_bays.loadBays(1).size(), 2);
    const int a = master(1), b = master(2), c = rcd();
    QVERIFY(a > 0 && b > 0 && c > 0);
    QVERIFY(m_bays.assign(1, BayPointSource::Master, {a, b}, first, &error));
    QVERIFY(m_bays.assign(1, BayPointSource::Rcd, {c}, second, &error));
    const auto points = m_points.loadAllMasterPoints(&error);
    QCOMPARE(points.size(), 2);
    QCOMPARE(points[0].bayId, first); QCOMPARE(points[1].bayName, QString("110kV 一号线"));
    QCOMPARE(m_points.loadRcdPoints(1).first().bayId, second);
    QCOMPARE(m_points.loadRcdPointByPointNo(1, 1).bayName, QString("220kV 一号线"));
    QVERIFY(m_bays.assign(1, BayPointSource::Master, {b}, 0, &error));
    const auto after = m_points.loadAllMasterPoints(&error);
    QCOMPARE(after[0].bayId, first); QCOMPARE(after[1].bayId, 0);
}

void BayStoreTest::invalidInputAndAtomicReplacement()
{
    QString error;
    for (const auto &name : QStringList{"", " ", " x", "x\nline", QString(256, 'x')}) {
        QCOMPARE(m_bays.saveBay(1, name, &error), 0); QVERIFY(!error.isEmpty());
    }
    const int oldBay = m_bays.saveBay(1, "110kV A", &error);
    const int newBay = m_bays.saveBay(1, "110kV B", &error);
    const int a = master(1), b = master(2);
    QVERIFY(m_bays.assign(1, BayPointSource::Master, {a, b}, oldBay, &error));
    QVERIFY(!m_bays.assign(1, BayPointSource::Master, {}, newBay, &error));
    QVERIFY(!m_bays.assign(1, BayPointSource::Master, {a, a}, newBay, &error));
    QVERIFY(!m_bays.assign(1, BayPointSource::Master, {a, 99999}, newBay, &error));
    QVERIFY(!m_bays.assign(1, BayPointSource::Master, {a}, 99999, &error));
    QVERIFY(!m_bays.assign(1, BayPointSource(9), {a}, newBay, &error));
    QSqlQuery query(m_db);
    QVERIFY(query.exec(QString("CREATE TRIGGER reject_second_bay BEFORE INSERT ON point_bay_binding WHEN NEW.master_point_id=%1 AND NEW.bay_id=%2 BEGIN SELECT RAISE(ABORT,'injected failure'); END").arg(b).arg(newBay)));
    QVERIFY(!m_bays.assign(1, BayPointSource::Master, {a, b}, newBay, &error));
    QVERIFY(error.contains("injected failure"));
    const auto after = m_points.loadAllMasterPoints(&error);
    QCOMPARE(after[0].bayId, oldBay); QCOMPARE(after[1].bayId, oldBay);
    QVERIFY(query.exec("DROP TRIGGER reject_second_bay"));
    QVERIFY(m_db.transaction());
    QVERIFY(m_bays.assign(1, BayPointSource::Master, {a, b}, newBay, &error));
    QVERIFY(m_db.rollback());
    QCOMPARE(m_points.loadAllMasterPoints().first().bayId, oldBay);
}

void BayStoreTest::projectBoundaryAndCascade()
{
    QString error;
    const int bay = m_bays.saveBay(1, "110kV A", &error);
    QCOMPARE(m_bays.saveBay(2, "220kV A", &error), 0);
    const int a = master();
    const int c = rcd();
    QVERIFY(m_bays.assign(1, BayPointSource::Master, {a}, bay, &error));
    QVERIFY(m_bays.assign(1, BayPointSource::Rcd, {c}, bay, &error));
    QSqlQuery query(m_db);
    QVERIFY(query.exec("PRAGMA foreign_keys=OFF"));
    const int other = m_points.saveMasterPoint(2, 7, "其他工程", "", PointType::YX, 7, 1);
    QVERIFY(other > 0);
    QVERIFY(query.exec("PRAGMA foreign_keys=ON"));
    QVERIFY(!m_bays.assign(1, BayPointSource::Master, {other}, bay, &error));
    QVERIFY(!m_bays.assign(2, BayPointSource::Master, {other}, 0, &error));
    QVERIFY(query.exec("UPDATE project SET point_match_mode='master_station_point_match'"));
    const auto foreignSnapshot = BayRepository::read(m_directory.path(), BayPointSource::Master);
    QVERIFY(!foreignSnapshot.error.isEmpty()); QVERIFY(foreignSnapshot.points.isEmpty());
    QVERIFY(!query.exec(QString("INSERT INTO point_bay_binding(project_id,bay_id,master_point_id) VALUES(1,%1,%2)").arg(bay).arg(other)));
    QVERIFY(!query.exec(QString("UPDATE point_bay_binding SET master_point_id=%1 WHERE master_point_id=%2").arg(other).arg(a)));
    QVERIFY(!query.exec(QString("INSERT INTO point_bay_binding(project_id,bay_id,master_point_id,rcd_point_id) VALUES(1,%1,%2,%3)").arg(bay).arg(a).arg(c)));
    QVERIFY(query.exec(QString("DELETE FROM master_point WHERE id=%1").arg(a)));
    const auto bindings = m_bays.loadBindings(1);
    QCOMPARE(bindings.size(), 1); QCOMPARE(bindings.first().rcdPointId, c);
    QVERIFY(query.exec(QString("DELETE FROM rcd_point WHERE id=%1").arg(c)));
    QVERIFY(m_bays.loadBindings(1).isEmpty()); QCOMPARE(m_bays.loadBays(1).size(), 1);
    const int replacement = master();
    QVERIFY(replacement > 0); QCOMPARE(m_points.loadAllMasterPoints().first().bayId, 0);
}

void BayStoreTest::explicitAndUniqueMappingInheritance()
{
    QString error;
    const int masterBay = m_bays.saveBay(1, "110kV master", &error);
    const int rcdBay = m_bays.saveBay(1, "220kV explicit", &error);
    const int a = master(), c = rcd();
    const int mappingId = m_mappings.savePointMapping(1, 0, c, a, 0, 1, "AUTO");
    QVERIFY(mappingId > 0);
    QVERIFY(m_bays.assign(1, BayPointSource::Master, {a}, masterBay, &error));
    auto links = m_mappings.loadPointMappings(1, &error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(links.size(), 1); QCOMPARE(links.first().bayId, masterBay);
    QCOMPARE(links.first().baySource, QString("MASTER_MAPPING"));
    QVERIFY(m_bays.assign(1, BayPointSource::Rcd, {c}, rcdBay, &error));
    links = m_mappings.loadPointMappings(1, &error);
    QCOMPARE(links.first().bayId, rcdBay); QCOMPARE(links.first().masterBayId, masterBay);
    QCOMPARE(links.first().baySource, QString("RCD_EXPLICIT"));
    QVERIFY(m_bays.assign(1, BayPointSource::Rcd, {c}, 0, &error));
    const int c2 = rcd(2);
    QVERIFY(m_mappings.savePointMapping(1, 0, c2, a, 0, 1, "AUTO") > 0);
    links = m_mappings.loadPointMappings(1, &error);
    QCOMPARE(links.size(), 2); QCOMPARE(links[0].bayId, 0); QCOMPARE(links[1].bayId, 0);
    QCOMPARE(m_points.loadAllMasterPoints().first().bayId, masterBay);
}

void BayStoreTest::repositoryUsesCurrentProjectAndLock()
{
    const int a = master(), c = rcd();
    auto result = BayRepository::create(m_directory.path(), "110kV 一号线");
    QVERIFY2(result.error.isEmpty(), qPrintable(result.error)); QVERIFY(result.bayId > 0);
    QCOMPARE(BayRepository::assign(m_directory.path(), BayPointSource::Rcd, {c}, result.bayId), QString());
    auto snapshot = BayRepository::read(m_directory.path(), BayPointSource::Rcd);
    QVERIFY2(snapshot.error.isEmpty(), qPrintable(snapshot.error));
    QCOMPARE(snapshot.points.size(), 1); QCOMPARE(snapshot.points.first().bayId, result.bayId);
    QCOMPARE(BayRepository::read(m_directory.path(), BayPointSource::Master).points.size(), 1);
    QVERIFY(!BayRepository::read(m_directory.path(), BayPointSource(9)).error.isEmpty());
    QSqlQuery query(m_db); QVERIFY(query.exec("UPDATE project SET point_match_mode='sequence_forwarding'"));
    QVERIFY(!BayRepository::read(m_directory.path(), BayPointSource::Master).error.isEmpty());
    QVERIFY(query.exec("UPDATE project SET point_match_mode='master_station_point_match'"));
    QVERIFY(BayRepository::assign(m_directory.path(), BayPointSource::Master, {a}, result.bayId).isEmpty());
    snapshot = BayRepository::read(m_directory.path(), BayPointSource::Master);
    QCOMPARE(snapshot.points.size(), 1); QCOMPARE(snapshot.points.first().bayId, result.bayId);
    QLockFile lock(m_directory.filePath(".qmlimport.lock")); lock.setStaleLockTime(0); QVERIFY(lock.tryLock());
    QVERIFY(!BayRepository::assign(m_directory.path(), BayPointSource::Master, {a}, 0).isEmpty());
    QVERIFY(!BayRepository::create(m_directory.path(), "110kV B").error.isEmpty());
    lock.unlock();
    QVERIFY(query.exec("DROP TABLE point_bay_binding"));
    QVERIFY(!BayRepository::read(m_directory.path(), BayPointSource::Master).error.isEmpty());
    QVERIFY(!BayRepository::create(m_directory.path(), "110kV C").error.isEmpty());
    QVERIFY(!m_db.tables().contains("point_bay_binding"));
}

QTEST_GUILESS_MAIN(BayStoreTest)
#include "baystoretest.moc"
