#include "ui/qml/states/communicationlogcontroller.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

namespace {
CommunicationEventRecord eventRecord(int id)
{
    CommunicationEventRecord record;
    record.protocol = QStringLiteral("IEC104");
    record.channelId = QStringLiteral("client");
    record.sessionId = QStringLiteral("s1");
    record.severity = QStringLiteral("warning");
    record.categoryKey = QStringLiteral("protocol");
    record.summary = QStringLiteral("event-%1").arg(id);
    return record;
}

ProtocolFrameRecord frameRecord(int id)
{
    ProtocolFrameRecord record;
    record.protocol = QStringLiteral("IEC104");
    record.channelId = QStringLiteral("client");
    record.sessionId = QStringLiteral("s1");
    record.direction = QStringLiteral("RX");
    record.layerKey = QStringLiteral("APDU");
    record.functionKey = QStringLiteral("U");
    record.summary = QStringLiteral("frame-%1").arg(id);
    record.rawBytes = QByteArray::fromHex("680407000000");
    record.monotonicOffsetUs = id * 50000;
    record.observedAtUtc = QDateTime::currentDateTimeUtc();
    record.timestampSource = QStringLiteral("protocol-callback");
    record.monotonicClock = QStringLiteral("process-steady-clock");
    record.remoteEndpoint = QStringLiteral("127.0.0.1:2404");
    record.correlationId = QStringLiteral("request-1");
    return record;
}

QJsonObject readJson(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return QJsonDocument::fromJson(file.readAll()).object();
}
}

class CommunicationLogSnapshotTest : public QObject
{
    Q_OBJECT
private slots:
    void includesPendingAndReportsOmissionWithoutChangingLiveState();
    void preservesClearAndCapacityLossHistory();
    void filteredExportFreezesScopeAndPreservesEvidence();
    void failedSaveCanRetryTheSameSnapshot();
    void rejectsMissingOrInvalidExports();
    void intervalsRequireMatchingTimeSources();
    void anomalyBoundaryDoesNotClaimThereAreNoAnomalies();
    void exportsExactAssociationFilter();
    void tracksUtcAndMonotonicSourcesIndependently();
    void searchesAllParsedFields();
};

void CommunicationLogSnapshotTest::includesPendingAndReportsOmissionWithoutChangingLiveState()
{
    CommunicationLogController controller;
    controller.setBufferingLimits(3, 3, 1);
    QVERIFY(controller.enqueueEvent(eventRecord(1)));
    QVERIFY(controller.enqueueFrame(frameRecord(1)));
    QTRY_COMPARE(controller.frameCount(), 1);
    controller.setPaused(true);
    for (int id = 2; id <= 5; ++id) {
        QVERIFY(controller.enqueueEvent(eventRecord(id)));
        QVERIFY(controller.enqueueFrame(frameRecord(id)));
    }
    controller.setFrameSearchText(QStringLiteral("missing"));
    QVERIFY(controller.captureSnapshot());
    QVERIFY(controller.paused());
    QCOMPARE(controller.frameCount(), 0);
    QCOMPARE(controller.pendingFrameCount(), 3);
    QCOMPARE(controller.omittedFrameCount(), quint64(1));
    controller.clearEvents();
    controller.clearFrames();
    QVERIFY(controller.enqueueFrame(frameRecord(6)));
    QTemporaryDir directory;
    const QString path = directory.filePath(QStringLiteral("snapshot.json"));
    QVERIFY(controller.exportSnapshot(QUrl::fromLocalFile(path)));
    QTRY_VERIFY(!controller.exporting());
    const auto json = readJson(path);
    QCOMPARE(json.value("version").toInt(), 2);
    QCOMPARE(json.value("events").toArray().size(), 4);
    const auto frames = json.value("frames").toArray();
    QCOMPARE(frames.size(), 4);
    QCOMPARE(frames.first().toObject().value("summary").toString(), QStringLiteral("frame-1"));
    QCOMPARE(frames.last().toObject().value("summary").toString(), QStringLiteral("frame-5"));
    QCOMPARE(frames.last().toObject().value("monotonicOffsetUs").toString(), QStringLiteral("250000"));
    const auto context = json.value("context").toObject();
    QCOMPARE(context.value("scope").toString(), QStringLiteral("all-retained-and-pending-records"));
    QCOMPARE(context.value("frames").toObject().value("pending").toInt(), 3);
    QCOMPARE(context.value("frames").toObject().value("queueOmittedSinceClear").toString(), QStringLiteral("1"));
    QCOMPARE(context.value("filters").toObject().value("frameSearch").toString(), QStringLiteral("missing"));
    QCOMPARE(context.value("exportedFrames").toObject().value("lastSequence").toString(), QStringLiteral("5"));
    QVERIFY(!context.value("completeness").toString().isEmpty());
}

void CommunicationLogSnapshotTest::preservesClearAndCapacityLossHistory()
{
    CommunicationLogController controller;
    controller.frameModelObject()->setCapacity(2, 1);
    controller.setBufferingLimits(10, 10, 1);
    for (int id = 1; id <= 3; ++id)
        QVERIFY(controller.enqueueFrame(frameRecord(id)));
    QTRY_COMPARE(controller.frameTotalCount(), 1);
    QCOMPARE(controller.omittedFrameCount(), quint64(2));
    controller.clearFrames();
    QVERIFY(controller.enqueueFrame(frameRecord(4)));
    QVERIFY(controller.captureSnapshot());
    QTemporaryDir directory;
    const QString path = directory.filePath(QStringLiteral("after-clear.json"));
    QVERIFY(controller.exportSnapshot(QUrl::fromLocalFile(path)));
    QTRY_VERIFY(!controller.exporting());
    const auto counts = readJson(path).value("context").toObject().value("frames").toObject();
    QCOMPARE(counts.value("cleared").toString(), QStringLiteral("1"));
    QCOMPARE(counts.value("omittedBeforeClear").toString(), QStringLiteral("2"));
}

void CommunicationLogSnapshotTest::filteredExportFreezesScopeAndPreservesEvidence()
{
    CommunicationLogController controller;
    controller.setBufferingLimits(10, 10, 1);
    QVERIFY(controller.enqueueFrame(frameRecord(1)));
    auto tx = frameRecord(2);
    tx.direction = QStringLiteral("TX");
    QVERIFY(controller.enqueueFrame(tx));
    QTRY_COMPARE(controller.frameCount(), 2);
    controller.setFrameDirectionFilter(QStringLiteral("TX"));
    QVERIFY(controller.prepareExport(QStringLiteral("frames")));
    controller.resetFilters();
    controller.clearFrames();
    QTemporaryDir directory;
    const QString path = directory.filePath(QStringLiteral("filtered.json"));
    QVERIFY(controller.exportPrepared(QUrl::fromLocalFile(path), QStringLiteral("json")));
    QTRY_VERIFY(!controller.exporting());
    auto json = readJson(path);
    QCOMPARE(json.value("frames").toArray().size(), 1);
    const auto frame = json.value("frames").toArray().first().toObject();
    QCOMPARE(frame.value("remoteEndpoint").toString(), tx.remoteEndpoint);
    QCOMPARE(frame.value("correlationId").toString(), tx.correlationId);
    QCOMPARE(frame.value("rawHex").toString(), QString::fromLatin1(tx.rawBytes.toHex(' ').toUpper()));
    QCOMPARE(frame.value("timestampSource").toString(), tx.timestampSource);
    QCOMPARE(json.value("context").toObject().value("filters").toObject().value("frameDirection").toString(), QStringLiteral("TX"));
    QVERIFY(!controller.exportPrepared(QUrl::fromLocalFile(path), QStringLiteral("json")));

    QVERIFY(controller.enqueueFrame(tx));
    QTRY_COMPARE(controller.frameCount(), 1);
    const QString textPath = directory.filePath(QStringLiteral("frames.txt"));
    QVERIFY(controller.exportCurrent(QStringLiteral("frames"), QUrl::fromLocalFile(textPath), QStringLiteral("txt")));
    QTRY_VERIFY(!controller.exporting());
    QFile text(textPath);
    QVERIFY(text.open(QIODevice::ReadOnly));
    const auto body = text.readAll();
    QVERIFY(body.contains("request-1"));
    QVERIFY(body.contains("127.0.0.1:2404"));
    QVERIFY(body.contains("monotonicOffsetUs"));
    QVERIFY(body.contains("queueOmittedSinceClear"));
}

void CommunicationLogSnapshotTest::failedSaveCanRetryTheSameSnapshot()
{
    CommunicationLogController controller;
    QVERIFY(controller.enqueueEvent(eventRecord(1)));
    QVERIFY(controller.captureSnapshot());
    QTemporaryDir directory;
    QVERIFY(controller.exportSnapshot(QUrl::fromLocalFile(directory.filePath("missing/snapshot.json"))));
    QTRY_VERIFY(!controller.exporting());
    QVERIFY(!controller.errorMessage().isEmpty());
    QVERIFY(controller.snapshotAvailable());
    const QString failure = controller.errorMessage();
    controller.clearEvents();
    QVERIFY(controller.enqueueEvent(eventRecord(2)));
    QCOMPARE(controller.errorMessage(), failure);
    const QString path = directory.filePath("retry.json");
    QVERIFY(controller.exportSnapshot(QUrl::fromLocalFile(path)));
    QTRY_VERIFY(!controller.exporting());
    QCOMPARE(readJson(path).value("events").toArray().first().toObject().value("summary").toString(), QStringLiteral("event-1"));
    controller.discardSnapshot();
    QVERIFY(!controller.snapshotAvailable());
    QVERIFY(!controller.exportSnapshot(QUrl::fromLocalFile(path)));
}

void CommunicationLogSnapshotTest::rejectsMissingOrInvalidExports()
{
    CommunicationLogController controller;
    QVERIFY(!controller.captureSnapshot());
    QVERIFY(!controller.prepareExport(QStringLiteral("unknown")));
    QVERIFY(!controller.prepareExport(QStringLiteral("frames")));
    QVERIFY(!controller.copySelectedEventDetails());
    QVERIFY(controller.enqueueFrame(frameRecord(1)));
    QVERIFY(controller.captureSnapshot());
    QVERIFY(!controller.exportSnapshot(QUrl(QStringLiteral("https://example.invalid/log.json"))));
    QVERIFY(controller.snapshotAvailable());
    QVERIFY(!controller.exporting());
}

void CommunicationLogSnapshotTest::intervalsRequireMatchingTimeSources()
{
    CommunicationLogController controller;
    controller.setBufferingLimits(10, 10, 1);
    QVERIFY(controller.enqueueFrame(frameRecord(1)));
    QTest::qWait(10);
    QVERIFY(controller.enqueueFrame(frameRecord(2)));
    QTRY_COMPARE(controller.frameCount(), 2);
    controller.selectFrameRow(1);
    QCOMPARE(controller.selectedFrameIntervalUs(), qint64(50000));
    auto differentSource = frameRecord(3);
    differentSource.timestampSource = QStringLiteral("gui-observation");
    QVERIFY(controller.enqueueFrame(differentSource));
    QTRY_COMPARE(controller.frameCount(), 3);
    controller.selectFrameRow(2);
    QCOMPARE(controller.selectedFrameIntervalUs(), qint64(-1));
    controller.clearFrames();
    auto unspecifiedClock = frameRecord(4);
    unspecifiedClock.monotonicClock.clear();
    QVERIFY(controller.enqueueFrame(unspecifiedClock));
    unspecifiedClock.monotonicOffsetUs += 50000;
    QVERIFY(controller.enqueueFrame(unspecifiedClock));
    QTRY_COMPARE(controller.frameCount(), 2);
    controller.selectFrameRow(1);
    QCOMPARE(controller.selectedFrameIntervalUs(), qint64(-1));
}

void CommunicationLogSnapshotTest::anomalyBoundaryDoesNotClaimThereAreNoAnomalies()
{
    CommunicationLogController controller;
    controller.setBufferingLimits(10, 10, 1);
    QVERIFY(!controller.selectAdjacentAnomaly(true));
    QVERIFY(controller.enqueueEvent(eventRecord(1)));
    QTRY_COMPARE(controller.eventCount(), 1);
    QSignalSpy view(&controller, &CommunicationLogController::viewRequested);
    QVERIFY(controller.selectAdjacentAnomaly(true));
    QCOMPARE(view.size(), 1);
    QCOMPARE(view.first().first().toInt(), 0);
    QVERIFY(!controller.selectAdjacentAnomaly(true));
    QCOMPARE(controller.statusMessage(), QStringLiteral("已到最后一个异常"));
    QVERIFY(!controller.selectAdjacentAnomaly(false));
    QCOMPARE(controller.statusMessage(), QStringLiteral("已到第一个异常"));
}

void CommunicationLogSnapshotTest::exportsExactAssociationFilter()
{
    CommunicationLogController controller;
    controller.setBufferingLimits(10, 10, 1);
    auto event = eventRecord(1);
    event.correlationId = QStringLiteral("request-1");
    QVERIFY(controller.enqueueEvent(event));
    QVERIFY(controller.enqueueFrame(frameRecord(1)));
    QTRY_COMPARE(controller.frameCount(), 1);
    controller.selectFrameRow(0);
    controller.showRelatedEvents();
    QTemporaryDir directory;
    const QString path = directory.filePath("association.json");
    QVERIFY(controller.exportCurrent(QStringLiteral("events"), QUrl::fromLocalFile(path), QStringLiteral("json")));
    QTRY_VERIFY(!controller.exporting());
    const auto filters = readJson(path).value("context").toObject().value("filters").toObject()
        .value("eventModel").toObject();
    QCOMPARE(filters.value("associationProtocol").toString(), QStringLiteral("IEC104"));
    QCOMPARE(filters.value("associationChannel").toString(), QStringLiteral("client"));
    QCOMPARE(filters.value("associationSession").toString(), QStringLiteral("s1"));
    QCOMPARE(filters.value("correlation").toString(), QStringLiteral("request-1"));
}

void CommunicationLogSnapshotTest::tracksUtcAndMonotonicSourcesIndependently()
{
    CommunicationLogController controller;
    controller.setBufferingLimits(10, 10, 1);
    auto frame = frameRecord(1);
    frame.observedAtUtc = {};
    QVERIFY(controller.enqueueFrame(frame));
    QTRY_COMPARE(controller.frameCount(), 1);
    const auto *record = controller.frameModelObject()->recordAt(0);
    QCOMPARE(record->timestampSource, QStringLiteral("gui-observation"));
    QCOMPARE(record->monotonicSource, QStringLiteral("protocol-callback"));
    QCOMPARE(record->monotonicOffsetUs, qint64(50000));
    QVERIFY(record->observedAtUtc.isValid());
}

void CommunicationLogSnapshotTest::searchesAllParsedFields()
{
    CommunicationLogController controller;
    controller.setBufferingLimits(10, 10, 1);
    auto frame = frameRecord(1);
    frame.fields.append({QStringLiteral("ASDU.IOA[4]"), QStringLiteral("654321"), {}, 0, 30, 3, true});
    QVERIFY(controller.enqueueFrame(frame));
    QTRY_COMPARE(controller.frameCount(), 1);
    controller.setFrameSearchText(QStringLiteral("654321"));
    QCOMPARE(controller.frameCount(), 1);
    controller.setFrameSearchText(QStringLiteral("654322"));
    QCOMPARE(controller.frameCount(), 0);
}

QTEST_MAIN(CommunicationLogSnapshotTest)
#include "communicationlogsnapshottest.moc"
