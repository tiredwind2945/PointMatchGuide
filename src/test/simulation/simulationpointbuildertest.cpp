#include "projectdata/pointtypes.h"
#include "simulation/core/simu104pointbuilder.h"
#include "simulation/core/simu61850pointbuilder.h"

#include <QtTest>

class SimulationPointBuilderTest : public QObject
{
    Q_OBJECT

private slots:
    void buildsAndSorts104Points();
    void filtersInvalid104Points();
    void buildsAndFilters61850Records();
    void acceptsEmptyInputs();
};

void SimulationPointBuilderTest::buildsAndSorts104Points()
{
    RcdPointRecord yc;
    yc.id = 20;
    yc.pointNo = 3;
    yc.pointType = PointType::YC;
    yc.name = QStringLiteral("电流");

    RcdPointRecord yx;
    yx.id = 10;
    yx.pointNo = 2;
    yx.pointType = PointType::YX;
    yx.name = QStringLiteral("位置");
    yx.description = QStringLiteral("断路器位置");

    PointMappingRecord mapping;
    mapping.id = 99;
    mapping.rcdPointId = yx.id;
    mapping.iedName = QStringLiteral("IED_A");
    mapping.checkStatus = QStringLiteral("PASS");

    const QVector<Simu104Point> points = buildSimu104Points({yc, yx}, {mapping});
    QCOMPARE(points.size(), 2);
    QCOMPARE(points.at(0).rcdPointId, yx.id);
    QCOMPARE(points.at(0).rcdName, QStringLiteral("断路器位置"));
    QCOMPARE(points.at(0).mappingId, 99);
    QCOMPARE(points.at(0).iedName, QStringLiteral("IED_A"));
    QCOMPARE(points.at(0).manualResult, QStringLiteral("已完成"));
    QCOMPARE(points.at(1).rcdPointId, yc.id);
    QVERIFY(points.at(0).ioa > 0);
    QVERIFY(points.at(1).ioa > 0);
}

void SimulationPointBuilderTest::filtersInvalid104Points()
{
    RcdPointRecord missingId;
    missingId.pointType = PointType::YX;
    missingId.pointNo = 1;

    RcdPointRecord unsupported;
    unsupported.id = 1;
    unsupported.pointType = PointType::Unknown;
    unsupported.pointNo = 1;

    QVERIFY(buildSimu104Points({missingId, unsupported}, {}).isEmpty());
}

void SimulationPointBuilderTest::buildsAndFilters61850Records()
{
    ScdPointRecord valid;
    valid.iedName = QStringLiteral("IED_A");
    valid.pointType = PointType::YC;
    valid.fc = QStringLiteral("MX");
    valid.reference = QStringLiteral("IED_ALD0/MMXU1$MX$A$mag$f");
    valid.description = QStringLiteral("A相电流");

    ScdPointRecord unsupported;
    unsupported.pointType = PointType::Unknown;
    unsupported.reference = QStringLiteral("IED_ALD0/LLN0$CF$Mod");

    const QVector<Simu61850Point> points = buildSimu61850Points({valid, unsupported});
    QCOMPARE(points.size(), 1);
    QCOMPARE(points.first().iedName, QStringLiteral("IED_A"));
    QCOMPARE(points.first().pointType, int(PointType::YC));
    QCOMPARE(points.first().desc, QStringLiteral("A相电流"));
}

void SimulationPointBuilderTest::acceptsEmptyInputs()
{
    QVERIFY(buildSimu104Points({}, {}).isEmpty());
    QVERIFY(buildSimu61850Points(QVector<ScdPointRecord>{}).isEmpty());
    QVERIFY(buildSimu61850Points(QVector<IEDInfo>{}).isEmpty());
}

QTEST_APPLESS_MAIN(SimulationPointBuilderTest)
#include "simulationpointbuildertest.moc"
