#pragma once

#include "store/facade/projectsessionrepository.h"
#include "engineeringimporttask.h"
#include <QVariantMap>
#include <memory>

class PreparedProjectScd;
struct ProjectScdPreview {
    QVariantMap information;
    QVector<ImportIedSummary> ieds;
    QString recognitionSummary;
    QString error;
    std::shared_ptr<const PreparedProjectScd> prepared;
    bool isValid() const { return prepared && error.isEmpty(); }
};

// New-project use case: immutable source snapshot, import, then publish a complete directory.
class ProjectCreationTask {
public:
    static ProjectScdPreview prepareScd(const QString &source);
    static NewProjectResult create(const NewProjectRequest &request,
                                  const std::shared_ptr<const PreparedProjectScd> &scd,
                                  const QVector<int> &selectedIeds);
};
