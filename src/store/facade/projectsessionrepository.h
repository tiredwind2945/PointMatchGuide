#pragma once
#include <QString>
struct NewProjectRequest {
    QString parentDirectory, name, station, voltage, description, mode;
    QString manufacturers;
};
struct NewProjectResult { QString directory, error; };
/// Creates a new isolated engineering database using existing Store schemas.
class ProjectSessionRepository {
public:
    static QString validate(const NewProjectRequest &request);
    static NewProjectResult create(const NewProjectRequest &request);
    static NewProjectResult publishCreated(const QString &stagedDirectory, const NewProjectRequest &request);
};
