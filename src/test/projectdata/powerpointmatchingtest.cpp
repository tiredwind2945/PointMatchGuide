#include "projectdata/matching/powerdictmanager.h"
#include "projectdata/matching/powerpointenginepro.h"

#include <QtTest>
#include <array>
#include <thread>

class PowerPointMatchingTest final : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase()
    {
        PowerDictManager::instance().loadFromResources();
        QVERIFY(PowerDictManager::instance().isDevice(QStringLiteral("断路器")));
        QCOMPARE(PowerDictManager::instance().normalize(QStringLiteral("开关")), QStringLiteral("断路器"));
    }
    void concurrentFirstMatches()
    {
        std::array<int, 4> failures { };
        std::array<std::thread, 4> workers;
        for (int i = 0; i < int(workers.size()); ++i)
            workers[i] = std::thread([&, i] {
                for (int n = 0; n < 32; ++n)
                    if (qAbs(PowerPointEnginePro::match(QStringLiteral("110kV1线101断路器合A相"),
                            QStringLiteral("110kV1线101断路器合A相")) - 1.25) >= 1e-12)
                        ++failures[i];
            });
        for (auto& worker : workers)
            worker.join();
        for (int failure : failures)
            QCOMPARE(failure, 0);
    }
    void scores_data()
    {
        QTest::addColumn<QString>("a");
        QTest::addColumn<QString>("b");
        QTest::addColumn<double>("expected");
        QTest::newRow("both-empty") << QString() << QString() << 0.80;
        QTest::newRow("one-empty") << QString() << QStringLiteral("abc") << 0.0;
        QTest::newRow("identical-text") << QStringLiteral("abc") << QStringLiteral("abc") << 0.80;
        QTest::newRow("insert-delete-substitute") << QStringLiteral("kitten") << QStringLiteral("sitting")
                                               << 0.80 * (1.0 - 3.0 / 7.0);
        QTest::newRow("transposition") << QStringLiteral("ab") << QStringLiteral("ba") << 0.0;
        QTest::newRow("prefix") << QStringLiteral("abc") << QStringLiteral("abcdef") << 0.40;
        QTest::newRow("chinese") << QStringLiteral("甲乙丙") << QStringLiteral("甲丁丙")
                                << 0.80 * (1.0 - 1.0 / 3.0);
        QTest::newRow("utf16-surrogates") << QString::fromUtf8("😀") << QString::fromUtf8("😃") << 0.40;
        QTest::newRow("embedded-null") << QString::fromLatin1("a\0b", 3) << QString::fromLatin1("a\0c", 3)
                                      << 0.80 * (1.0 - 1.0 / 3.0);
        QTest::newRow("voltage-unscored") << QStringLiteral("110kV") << QStringLiteral("110kV") << 0.80;
        QTest::newRow("line") << QStringLiteral("1线") << QStringLiteral("1线") << 0.90;
        QTest::newRow("bay") << QStringLiteral("101") << QStringLiteral("101") << 0.95;
        QTest::newRow("measure-unscored") << QStringLiteral("电压") << QStringLiteral("电压") << 0.80;
        QTest::newRow("all-semantic-fields") << QStringLiteral("110kV1线101断路器合A相")
                                            << QStringLiteral("110kV1线101断路器合A相") << 1.25;
        QTest::newRow("synonyms") << QStringLiteral("101开关合闸") << QStringLiteral("101断路器合")
                                 << 0.30 + 0.80 * (1.0 - 4.0 / 7.0);
        QTest::newRow("last-token-wins") << QStringLiteral("开关合分") << QStringLiteral("断路器分")
                                        << 0.15 + 0.80 * (1.0 - 3.0 / 4.0);
        QTest::newRow("unequal-long-text") << QString(64, QChar('x')) << QString(4096, QChar('x'))
                                          << 0.80 * 64.0 / 4096.0;
    }
    void scores()
    {
        QFETCH(QString, a);
        QFETCH(QString, b);
        QFETCH(double, expected);
        const auto score = PowerPointEnginePro::match(a, b);
        QVERIFY2(qAbs(score - expected) < 1e-12, qPrintable(QString("score=%1 expected=%2")
            .arg(score, 0, 'g', 16).arg(expected, 0, 'g', 16)));
        QCOMPARE(PowerPointEnginePro::match(b, a), score);
    }
};

QTEST_GUILESS_MAIN(PowerPointMatchingTest)
#include "powerpointmatchingtest.moc"
