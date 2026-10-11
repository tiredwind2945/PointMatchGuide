#include "pointmatch/sequenceforwarding/core/sequenceforwardingmapping.h"
#include "projectdata/pointtypes.h"
#include <QtTest>

using namespace SequenceForwardingMapping;
namespace {
ScdPointRecord point(int id, const QString& reference)
{
    ScdPointRecord p;
    p.id = id;
    p.reference = reference;
    p.pointType = PointType::YX;
    p.iedName = "IED";
    return p;
}
}
class SequenceForwardingMappingTest : public QObject
{
    Q_OBJECT
private slots:
    void lookupPriority()
    {
        const QString query = "IED/LD$ST$Pos$stVal$quality";
        const QString normalized = "IED/LD$ST$Pos$stVal.quality";
        const QString prefixPoint = "IED/LD$ST$Pos.stVal.extra";
        QHash<QString, ScdPointRecord> points{{query, point(30, query)},
            {normalized, point(20, normalized)}, {prefixPoint, point(1, prefixPoint)}};
        QCOMPARE(ScdIndex(points).find(query)->id, 30);
        points.remove(query);
        QCOMPARE(ScdIndex(points).find(query)->id, 20);
        points.remove(normalized);
        QCOMPARE(ScdIndex(points).find(query)->id, 1);
    }
    void prefixKeepsSmallestId()
    {
        const QString query = "IED/LD$ST$Pos$st";
        ScdIndex index({{"different hash key", point(8, "IED/LD$ST$Pos.stA")},
            {"second", point(2, "IED/LD$ST$Pos.stZ")},
            {"other", point(1, "OTHER/LD$ST$Pos.st")}});
        // Partial prefixes and record references retain the existing fallback contract.
        for (int i = 0; i < 3; ++i) {
            QCOMPARE(index.find(query)->id, 2);
            QCOMPARE(index.find(query + "$anything")->id, 2);
        }
    }
    void stateLeafCompatibility()
    {
        const QString general = "IED/LD$ST$Pos$general";
        const QString state = "IED/LD$ST$Pos$stVal";
        QCOMPARE(ScdIndex({{state, point(2, state)}}).find(general)->id, 2);
        QCOMPARE(ScdIndex({{general, point(3, general)}}).find(state)->id, 3);
        QCOMPARE(ScdIndex({{state, point(2, state)}}).find("IED/LD$ST$Pos$GENERAL")->id, 2);
        const QString prefix = "IED/LD$ST$Pos.general.ext";
        QCOMPARE(ScdIndex({{state, point(2, state)}, {prefix, point(9, prefix)}}).find(general)->id, 9);
    }
    void missingAndSnapshotReplacement()
    {
        ScdIndex index;
        for (const auto& ref : QStringList{"", "unknown", "IED/LD$ST$Pos$general"})
            QVERIFY(!index.find(ref));
        const QString ref = "IED/LD$ST$Pos$general";
        QHash<QString, ScdPointRecord> source{{ref, point(4, ref)}};
        index = ScdIndex(source);
        source.clear();
        QCOMPARE(index.find(ref)->id, 4);
        ScdIndex copy = index;
        index = {};
        QVERIFY(!index.find(ref));
        QCOMPARE(copy.find(ref)->id, 4);
        copy = ScdIndex({{ref, point(7, ref)}});
        QCOMPARE(copy.find(ref)->id, 7);
        QVERIFY(!copy.find("IED/LD$ST$Other$stVal"));
    }
    void mergedChildMapping()
    {
        RcdPointRecord rcd;
        rcd.reference = "DST1";
        rcd.selectedMergedReference = "IED/LD$ST$Pos$stVal";
        PointMappingRecord mapping;
        mapping.id = 12;
        mapping.masterPointId = 13;
        mapping.mappingStatus = "AUTO";
        mapping.scdPointId = 99;
        mapping.scdReference = "old";
        mapping.scdPointType = PointType::YC;
        mapping.iedName = "old";
        const ScdIndex index({{rcd.selectedMergedReference, point(5, rcd.selectedMergedReference)}});
        QVERIFY(usesMergedChild(rcd, index));
        auto effective = effectiveMapping(rcd, mapping, index);
        QCOMPARE(effective.scdPointId, 5);
        QCOMPARE(effective.scdReference, rcd.selectedMergedReference);
        QCOMPARE(effective.scdPointType, PointType::YX);
        QCOMPARE(effective.iedName, "IED");
        QCOMPARE(effective.id, 12);
        QCOMPARE(effective.masterPointId, 13);
        QCOMPARE(effective.mappingStatus, "AUTO");
        effective = effectiveMapping(rcd, mapping, {});
        QCOMPARE(effective.scdPointId, 0);
        QVERIFY(effective.scdReference.isEmpty() && effective.iedName.isEmpty());
        QCOMPARE(effective.scdPointType, PointType::Unknown);
        QCOMPARE(effective.masterPointId, 13);
        rcd.reference = rcd.selectedMergedReference;
        QVERIFY(!usesMergedChild(rcd, index));
        QCOMPARE(effectiveMapping(rcd, mapping, index).scdPointId, 99);
        rcd.reference = "missing";
        rcd.selectedMergedReference.clear();
        QVERIFY(!usesMergedChild(rcd, index));
        QCOMPARE(effectiveMapping(rcd, mapping, index).scdPointId, 99);
    }
};
QTEST_GUILESS_MAIN(SequenceForwardingMappingTest)
#include "sequenceforwardingmappingtest.moc"
