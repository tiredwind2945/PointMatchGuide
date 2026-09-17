#include "report/reportintegrity.h"

#include <QCoreApplication>
#include <QFile>
#include <QTemporaryDir>

#include <cstdio>

int main(int argc, char *argv[])
{
    QCoreApplication application(argc, argv);
    QTemporaryDir directory;
    if (!directory.isValid())
        return 1;

    const QString reportPath = directory.filePath(QStringLiteral("acceptance.pdf"));
    QFile report(reportPath);
    if (!report.open(QIODevice::WriteOnly)
        || report.write("signed acceptance report") < 0) {
        return 2;
    }
    report.close();

    ReportSealResult seal;
    if (!ReportIntegrity::seal(reportPath, QStringLiteral("report-001"),
                               QStringLiteral("operator-a"),
                               QStringLiteral("2026-09-17T10:00:00.000+08:00"), &seal)) {
        std::fprintf(stderr, "seal failed: %s\n", seal.error.toUtf8().constData());
        return 3;
    }
    QString error;
    if (seal.sha256.size() != 64 || !QFile::exists(seal.manifestPath)
        || !ReportIntegrity::verify(reportPath, &error)) {
        std::fprintf(stderr, "verification failed: %s\n", error.toUtf8().constData());
        return 4;
    }

    QFile::setPermissions(reportPath, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    if (!report.open(QIODevice::Append) || report.write("tampered") < 0)
        return 5;
    report.close();
    if (ReportIntegrity::verify(reportPath, &error) || !error.contains(QStringLiteral("SHA-256")))
        return 6;

    QFile::setPermissions(reportPath, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    QFile::setPermissions(seal.manifestPath, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    std::printf("report integrity: PASS\n");
    return 0;
}
