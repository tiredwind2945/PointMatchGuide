#include "pointmatch/common/core/pointmatchselection.h"

#include <QCoreApplication>
#include <QDebug>

namespace {

PointMappingRecord mapping(int id)
{
    PointMappingRecord record;
    record.id = id;
    return record;
}

bool check(bool condition, const char *message)
{
    if (!condition)
        qCritical() << message;
    return condition;
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    const QVector<PointMappingRecord> mappings{mapping(1), mapping(2), mapping(3)};

    const auto normal = selectPointMappings(mappings, {3, 1});
    if (!check(normal.size() == 2 && normal[0].id == 1 && normal[1].id == 3,
               "selected mappings must preserve point-table order")) return 1;

    const auto duplicate = selectPointMappings(mappings, {2, 2, 99});
    if (!check(duplicate.size() == 1 && duplicate[0].id == 2,
               "duplicate and unknown ids must not create extra tasks")) return 1;

    if (!check(selectPointMappings(mappings, {}).isEmpty(),
               "empty selection must produce no tasks")) return 1;
    return 0;
}
