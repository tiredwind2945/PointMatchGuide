#include "mastersimvalidation.h"

#include <QCoreApplication>
#include <QDebug>

namespace {

int failures = 0;

void expect(bool condition, const char *message)
{
    if (!condition) {
        qCritical() << message;
        ++failures;
    }
}

MasterPointRecord master(int id, int ioa, int type, const QString &name)
{
    MasterPointRecord point;
    point.id = id;
    point.ioa = ioa;
    point.pointType = type;
    point.name = name;
    point.ratio = 1.0;
    return point;
}

RcdPointRecord rcd(int id, int ioa, int type, const QString &name)
{
    RcdPointRecord point;
    point.id = id;
    point.pointNo = ioa;
    point.pointType = type;
    point.name = name;
    return point;
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    using namespace MasterSimValidation;

    expect(!evaluateAdmission(false, false, {}).allowed, "missing point table must block");
    expect(!evaluateAdmission(true, true, {master(1, 0, PointType::YX, "A")}).allowed,
           "invalid IOA must block");
    expect(!evaluateAdmission(true, true,
             {master(1, 7, PointType::YX, "A"), master(2, 7, PointType::YC, "B")}).allowed,
           "duplicate IOA across types must block");
    expect(evaluateAdmission(true, true, {master(1, 7, PointType::YX, "开关动作")}).allowed,
           "valid point table must pass without RCD");

    const auto skipped = compare({master(1, 7, PointType::YX, "开关动作")}, {});
    expect(skipped.points.first().severity == Severity::Skipped,
           "missing optional RCD must be skipped");

    const auto report = compare(
        {master(1, 7, PointType::YX, "开关动作"),
         master(2, 8, PointType::YC, "母线电压")},
        {rcd(11, 7, PointType::YX, " 开关动作 "),
         rcd(12, 8, PointType::YX, "母线电压"),
         rcd(13, 9, PointType::YX, "多余点")});
    expect(report.statistics.consistent == 1, "exact IOA/type/name must pass");
    expect(report.statistics.typeMismatch == 1, "same IOA different type must be reported");
    expect(report.statistics.rcdExtra == 1, "extra RCD point must be counted");
    expect(report.statistics.consistencyRate == 50.0, "rate denominator must be master total");

    const auto similar = compare({master(5, 10, PointType::YX, "1号开关动作")},
                                 {rcd(15, 10, PointType::YX, "1号开关 动作")}, {5});
    expect(similar.statistics.basicallyConsistent == 1,
           "manually confirmed similar name must be basically consistent");

    return failures == 0 ? 0 : 1;
}
