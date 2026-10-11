#include "simulation/core/mmsreferenceindex.h"

#include <QtTest>

class MmsReferenceIndexTest : public QObject
{
    Q_OBJECT
private slots:
    void referenceVariants_data()
    {
        QTest::addColumn<QString>("stored");
        QTest::addColumn<QString>("received");
        const auto row = [](const char *name, const char *stored, const char *received) {
            QTest::newRow(name) << QString::fromLatin1(stored) << QString::fromLatin1(received);
        };
        row("full", "IEDLD0/CSWI1$CO$Pos$stVal", "IEDLD0/CSWI1$CO$Pos$stVal");
        row("stripped", "IEDLD0/CSWI1$CO$Pos$stVal", "LD0/CSWI1$CO$Pos$stVal");
        row("operate-do", "IEDLD0/CSWI1$CO$Pos", "LD0/CSWI1$CO$Pos$Oper");
        row("select-trailing-dollar", "IEDLD0/CSWI1$CO$Pos$", "LD0/CSWI1$CO$Pos$SBOw");
        row("cancel-stval", "IEDLD0/CSWI1$CO$Pos$stVal", "LD0/CSWI1$CO$Pos$Cancel");
        row("mag", "IEDLD0/MMXU1$MX$A$stVal", "LD0/MMXU1$MX$A$mag$f");
        row("complex-mag", "IEDLD0/MMXU1$MX$A$stVal", "LD0/MMXU1$MX$A$cVal$mag$f");
        row("dotted-input", "IEDLD0/MMXU1$MX$A$phsA$stVal", "LD0/MMXU1$MX$A.phsA$mag$f");
        row("setpoint", "IEDLD0/AVCO1$SP$VRtg$setMag$f", "LD0/AVCO1$SP$VRtg$setMag$f");
    }

    void referenceVariants()
    {
        QFETCH(QString, stored);
        QFETCH(QString, received);
        MmsReferenceIndex index;
        index.loadPoints({{"IED", stored}});
        QCOMPARE(index.normalize(received), stored);
    }

    void unknownAndReload()
    {
        MmsReferenceIndex index;
        const QString reference = "LD0/CSWI1$CO$Pos$Oper";
        QCOMPARE(index.normalize(reference), reference);
        index.loadPoints({{"IED", "IEDLD0/CSWI1$CO$Pos$stVal"}, {"IED", ""}});
        QCOMPARE(index.normalize(reference), QString("IEDLD0/CSWI1$CO$Pos$stVal"));
        QCOMPARE(index.normalize(""), QString());
        QCOMPARE(index.normalize("unknown"), QString("unknown"));
        QCOMPARE(index.normalize("OtherLD0/CSWI1$CO$Pos$Oper"), QString("OtherLD0/CSWI1$CO$Pos$Oper"));
        index.loadPoints({{"NEXT", "NEXTLD1/CSWI1$CO$Pos$stVal"}});
        QCOMPARE(index.normalize(reference), reference);
        QCOMPARE(index.normalize("LD1/CSWI1$CO$Pos$Oper"), QString("NEXTLD1/CSWI1$CO$Pos$stVal"));
        index.loadPoints({});
        QCOMPARE(index.normalize("LD1/CSWI1$CO$Pos$Oper"), QString("LD1/CSWI1$CO$Pos$Oper"));
    }

    void ambiguousReferencesKeepPriority()
    {
        MmsReferenceIndex index;
        const MmsPointReference a{"A", "ALD0/MMXU1$MX$A$phsA$stVal"};
        const MmsPointReference b{"B", "BLD0/MMXU1$MX$A$phsA$stVal"};
        const MmsPointReference dotted{"Z", "LD0/MMXU1$MX$A.phsA$stVal"};
        const QString reference = "LD0/MMXU1$MX$A.phsA$stVal";
        index.loadPoints({dotted, b, a, a});
        QCOMPARE(index.normalize(reference), a.reference);
        QCOMPARE(index.normalize(b.reference), b.reference);
        index.loadPoints({a, b, dotted});
        QCOMPARE(index.normalize(reference), a.reference);

        index.loadPoints({{"IED", "IEDLD0/CSWI1$CO$Pos$stVal"},
                          {"IED", "IEDLD0/CSWI1$CO$Pos"}});
        QCOMPARE(index.normalize("LD0/CSWI1$CO$Pos$Oper"), QString("IEDLD0/CSWI1$CO$Pos"));
    }
};

QTEST_GUILESS_MAIN(MmsReferenceIndexTest)
#include "mmsreferenceindextest.moc"
