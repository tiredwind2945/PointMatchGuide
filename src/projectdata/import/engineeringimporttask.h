#pragma once

#include "pointtableimportpreview.h"
#include <QStringList>
#include <QVector>
#include <memory>

class PreparedEngineeringImport;

struct ImportIedSummary
{
    QString name;
    QString description;
    QStringList addresses;
    int pointCount = 0;
};

struct EngineeringImportPreview
{
    int fileType = 0;
    QVector<ImportIedSummary> ieds;
    QVector<PointTableTypeSummary> pointTypes;
    QVector<int> offsets;
    bool generatedFromRcd = false;
    bool replacingCurrent = false;
    QString previousFileName;
    QString previousVersion;
    qint64 previousCount = 0;
    QString sourceFileName;
    qint64 parsedCount = 0;
    QString recognitionSummary;
    QString error;
    // Owns the stable copy and project lock, but never a database connection or QObject.
    std::shared_ptr<PreparedEngineeringImport> prepared;
    bool isValid() const { return prepared && error.isEmpty(); }
};

struct EngineeringImportResult
{
    bool committed = false;
    int saved = 0;
    QString error;
};

class EngineeringImportTask
{
public:
    static EngineeringImportPreview prepare(const QString &projectDirectory,
                                             const QString &sourceFile, int fileType);
    static EngineeringImportPreview prepareGeneratedMaster(const QString &projectDirectory);
    static EngineeringImportResult commit(const std::shared_ptr<PreparedEngineeringImport> &prepared,
                                           const QVector<int> &iedIndexes, const QVector<int> &offsets);
    /// Cancel an uncommitted preview; repeated calls are harmless, running writes are not interrupted.
    static void discard(const std::shared_ptr<PreparedEngineeringImport> &prepared);
};
