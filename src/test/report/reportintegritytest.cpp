#include "report/reportintegrity.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QtTest>

class ReportIntegrityTest final : public QObject
{
    Q_OBJECT
    static bool writeFile(const QString &path, const QByteArray &bytes)
    {
        QFile file(path);
        return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
    }
    static QByteArray readFile(const QString &path)
    {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    }
    static bool prepare(QTemporaryDir &directory, QString &source, ReportSealResult &seal)
    {
        if (!directory.isValid() || !QDir(directory.path()).mkdir("staging"))
            return false;
        source = directory.filePath("staging/report.xlsx");
        return writeFile(source, "saved snapshot")
            && ReportIntegrity::seal(source, "report-id", "operator", "2026-10-11", &seal);
    }
private slots:
    void publishesReadOnlyFilesAndWithdrawsBoth()
    {
        QTemporaryDir directory;
        QString source;
        ReportSealResult seal;
        QVERIFY(prepare(directory, source, seal));
        const auto destination = directory.filePath("report.xlsx");
        const auto published = ReportIntegrity::publish(source, destination, seal.manifestPath);
        QCOMPARE(published.status, ReportPublishResult::Published);
        QVERIFY(published.cleanupComplete);
        QCOMPARE(readFile(destination), QByteArray("saved snapshot"));
        QCOMPARE(readFile(destination + ".sha256.json"), readFile(seal.manifestPath));
        QVERIFY(ReportIntegrity::verify(destination));
        for (const auto &path : {destination, destination + ".sha256.json"})
            QVERIFY(!(QFile::permissions(path) & QFile::WriteOwner));
        QVERIFY(ReportIntegrity::withdraw(destination));
        QVERIFY(!QFileInfo::exists(destination));
        QVERIFY(!QFileInfo::exists(destination + ".sha256.json"));
        QVERIFY(ReportIntegrity::verify(source));
    }
    void keepsExistingReportAndManifest()
    {
        QTemporaryDir directory;
        QString source;
        ReportSealResult seal;
        QVERIFY(prepare(directory, source, seal));
        const auto destination = directory.filePath("report.xlsx");
        QVERIFY(writeFile(destination, "existing report"));
        QVERIFY(writeFile(destination + ".sha256.json", "existing manifest"));
        const auto published = ReportIntegrity::publish(source, destination, seal.manifestPath);
        QCOMPARE(published.status, ReportPublishResult::ReportCopyFailed);
        QCOMPARE(readFile(destination), QByteArray("existing report"));
        QCOMPARE(readFile(destination + ".sha256.json"), QByteArray("existing manifest"));
    }
    void keepsOccupiedManifestAndWithdrawsNewReport()
    {
        QTemporaryDir directory;
        QString source;
        ReportSealResult seal;
        QVERIFY(prepare(directory, source, seal));
        const auto destination = directory.filePath("report.xlsx");
        QVERIFY(writeFile(destination + ".sha256.json", "existing manifest"));
        const auto published = ReportIntegrity::publish(source, destination, seal.manifestPath);
        QCOMPARE(published.status, ReportPublishResult::ManifestCopyFailed);
        QVERIFY(published.cleanupComplete);
        QVERIFY(!QFileInfo::exists(destination));
        QCOMPARE(readFile(destination + ".sha256.json"), QByteArray("existing manifest"));
        QVERIFY(ReportIntegrity::verify(source));
    }
    void missingSource_data()
    {
        QTest::addColumn<bool>("missingReport");
        QTest::newRow("missing-report") << true;
        QTest::newRow("missing-manifest") << false;
    }
    void missingSource()
    {
        QFETCH(bool, missingReport);
        QTemporaryDir directory;
        QString source;
        ReportSealResult seal;
        QVERIFY(prepare(directory, source, seal));
        const auto removed = missingReport ? source : seal.manifestPath;
        QVERIFY(QFile::setPermissions(removed, QFile::ReadOwner | QFile::WriteOwner));
        QVERIFY(QFile::remove(removed));
        const auto destination = directory.filePath("report.xlsx");
        const auto published = ReportIntegrity::publish(source, destination, seal.manifestPath);
        QCOMPARE(published.status, missingReport ? ReportPublishResult::ReportCopyFailed
                                               : ReportPublishResult::ManifestCopyFailed);
        QVERIFY(published.cleanupComplete);
        QVERIFY(!QFileInfo::exists(destination));
        QVERIFY(!QFileInfo::exists(destination + ".sha256.json"));
    }
    void withdrawalAttemptsBothFiles_data()
    {
        QTest::addColumn<bool>("replaceReport");
        QTest::newRow("report-cleanup-fails") << true;
        QTest::newRow("manifest-cleanup-fails") << false;
    }
    void withdrawalAttemptsBothFiles()
    {
        QFETCH(bool, replaceReport);
        QTemporaryDir directory;
        QString source;
        ReportSealResult seal;
        QVERIFY(prepare(directory, source, seal));
        const auto destination = directory.filePath("report.xlsx");
        QCOMPARE(ReportIntegrity::publish(source, destination, seal.manifestPath).status,
                 ReportPublishResult::Published);
        const auto replaced = replaceReport ? destination : destination + ".sha256.json";
        const auto other = replaceReport ? destination + ".sha256.json" : destination;
        QVERIFY(QFile::setPermissions(replaced, QFile::ReadOwner | QFile::WriteOwner));
        QVERIFY(QFile::remove(replaced));
        QVERIFY(QDir().mkdir(replaced));
        QVERIFY(writeFile(QDir(replaced).filePath("keep"), "external file"));
        QVERIFY(!ReportIntegrity::withdraw(destination));
        QVERIFY(!QFileInfo::exists(other));
        QVERIFY(QFileInfo(replaced).isDir());
        // 清理会恢复文件写权限；重新开放临时目录遍历权限后核对残留内容。
        QVERIFY(QFile::setPermissions(replaced, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        QCOMPARE(readFile(QDir(replaced).filePath("keep")), QByteArray("external file"));
    }
};

QTEST_GUILESS_MAIN(ReportIntegrityTest)
#include "reportintegritytest.moc"
