#include "platform/network/common/qmlnetworkoperation.h"
#include "platform/network/common/networkinterfacequery.h"
#include "platform/filetransfer/sftptransfer.h"
#include <QSignalSpy>
#include <QtTest>

class WindowsDemoTest final : public QObject
{
    Q_OBJECT
private slots:
    void operationsFailWithoutLaunching()
    {
        bool launched = false;
        QmlNetworkOperation operation(nullptr, [&launched](QProcess *, const QString &) { launched = true; });
        QSignalSpy finished(&operation, &QmlNetworkOperation::finished);
        operation.start({}, {}, 102, false);
        operation.start({}, {}, 102, true);
        operation.startStatic104({});
        operation.startStatic104Batch({});
        operation.startCombined({}, {}, {}, {}, 102);
        operation.startCombined104({}, {});
        operation.startTimeSync({});
        QCOMPARE(finished.size(), 7);
        for (const auto &result : finished) {
            QCOMPARE(result.at(0).toBool(), false);
            QCOMPARE(result.at(1).value<qintptr>(), qintptr(-1));
            QVERIFY(result.at(2).toString().contains(QStringLiteral("演示版")));
        }
        QVERIFY(!launched);
        QVERIFY(!operation.busy());
    }
    void sftpIsRejectedBeforeLaunching()
    {
        SftpTransfer transfer;
        QSignalSpy changed(&transfer, &SftpTransfer::changed);
        QVERIFY(!transfer.start({}));
        QVERIFY(!transfer.busy());
        QVERIFY(transfer.message().contains(QStringLiteral("演示版")));
        QCOMPARE(changed.size(), 1);
    }
    void absentInterfaceIsInvalid()
    {
        const auto info = NetworkInterfaceQuery::find(QStringLiteral("pointmatchguide-missing-interface"));
        QVERIFY(!info.valid);
        QVERIFY(info.ipv4Entries.isEmpty());
    }
};
QTEST_GUILESS_MAIN(WindowsDemoTest)
#include "windowsdemotest.moc"
