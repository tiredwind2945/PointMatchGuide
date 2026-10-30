#include "ui/qml/states/communicationlogcontroller.h"

#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QSignalSpy>
#include <QtTest>

#include <memory>

namespace {
CommunicationEventRecord eventRecord(const QString &correlation = QStringLiteral("request-1"))
{
    CommunicationEventRecord record;
    record.protocol = QStringLiteral("IEC104");
    record.channelId = QStringLiteral("client");
    record.sessionId = QStringLiteral("session-1");
    record.severity = QStringLiteral("info");
    record.categoryKey = QStringLiteral("command");
    record.summary = QStringLiteral("Request accepted");
    record.correlationId = correlation;
    return record;
}

ProtocolFrameRecord frameRecord(const QString &correlation = QStringLiteral("request-1"))
{
    ProtocolFrameRecord record;
    record.protocol = QStringLiteral("IEC104");
    record.channelId = QStringLiteral("client");
    record.sessionId = QStringLiteral("session-1");
    record.direction = QStringLiteral("RX");
    record.layerKey = QStringLiteral("apdu");
    record.functionKey = QStringLiteral("i-format");
    record.summary = QStringLiteral("Request frame");
    record.monotonicClock = QStringLiteral("test-clock");
    record.monotonicSource = QStringLiteral("test-capture");
    record.rawBytes = QByteArray::fromHex("680e000000002d010601010000000081");
    record.correlationId = correlation;
    return record;
}

std::unique_ptr<QObject> detailBindings(QQmlEngine &engine, CommunicationLogController &controller)
{
    engine.rootContext()->setContextProperty(QStringLiteral("controller"), &controller);
    QQmlComponent component(&engine);
    component.setData(R"(
import QtQml
QtObject {
    property double interval: controller.selectedFrameIntervalUs
    property string correlation: controller.selectedFrameCorrelationId
})", QUrl());
    return std::unique_ptr<QObject>(component.create());
}
}

class CommunicationLogRegressionTest : public QObject
{
    Q_OBJECT

private slots:
    void relatedEventNavigationClearsFiltersAndKeepsExactScope();
    void invalidRelatedEventNavigationKeepsFilters_data();
    void invalidRelatedEventNavigationKeepsFilters();
    void frameIntervalBindingFollowsFiltersAndTrimming();
    void retainedFrameAssociationRefreshesFilteredRows_data();
    void retainedFrameAssociationRefreshesFilteredRows();
    void retainedFrameAssociationUpdatesSelectedBinding();
    void failedFrameAssociationPreservesFilteredRows_data();
    void failedFrameAssociationPreservesFilteredRows();
    void acknowledgesOnlyRequestedRecordKinds();
    void mmsConnectionAndServiceFilters();
};

void CommunicationLogRegressionTest::mmsConnectionAndServiceFilters()
{
    CommunicationLogController controller;
    controller.setBufferingLimits(20, 20, 1);
    auto add = [&](const QString &channel, const QString &session, const QString &kind,
                   const QString &scope, const QString &summary, const QString &time) {
        auto record = eventRecord();
        record.protocol = QStringLiteral("IEC 61850");
        record.channelId = channel;
        record.sessionId = session;
        record.categoryKey = scope == QStringLiteral("service") ? scope : QStringLiteral("association");
        record.summary = summary;
        record.observedAtUtc = QDateTime::fromString(time, Qt::ISODate);
        record.metadata = {{QStringLiteral("eventKind"), kind}, {QStringLiteral("eventScope"), scope}};
        return controller.enqueueEvent(record);
    };
    QVERIFY(add("61850 服务", {}, {}, "service", "service started", "2026-10-30T00:00:00Z"));
    QVERIFY(add("IED A", "s1", "associationConnected", {}, "client connected", "2026-10-30T02:00:00Z"));
    QVERIFY(add("IED A", "s1", "associationRefreshed", {}, "client refreshed", "2026-10-30T01:00:00Z"));
    QVERIFY(add("IED A", "s1", "associationDisconnected", {}, "client disconnected", "2026-10-30T03:00:00Z"));
    QVERIFY(add("IED B", "s2", "associationConnected", {}, "other connected", "2026-10-30T04:00:00Z"));
    QVERIFY(add("IED A", "s1", "localAbortRequested", {}, "local abort requested", "2026-10-30T05:00:00Z"));
    QVERIFY(add("IED A", "s1", "disconnectIndication", {}, "stack indication", "2026-10-30T06:00:00Z"));
    QVERIFY(add("61850 服务", {}, "associationRejected", {}, "client rejected", "2026-10-30T07:00:00Z"));
    QTRY_COMPARE(controller.eventTotalCount(), 8);
    controller.setChannelFilter("IED A");
    controller.setSessionFilter("s1");
    QCOMPARE(controller.eventCount(), 5);
    controller.setEventConnectionChangesOnly(true);
    QCOMPARE(controller.eventCount(), 4);
    controller.setIncludeServiceEvents(true);
    QCOMPARE(controller.eventCount(), 5);
    controller.setEventSearchText("service");
    QCOMPARE(controller.eventCount(), 1);
    controller.selectEventRow(0);
    const auto shownTime = QDateTime::fromString(controller.selectedEventData().value("fullTimestamp").toString(), Qt::ISODateWithMs);
    QVERIFY(shownTime.timeSpec() != Qt::LocalTime);
    QCOMPARE(shownTime.toUTC(), QDateTime::fromString("2026-10-30T00:00:00Z", Qt::ISODate));
    QVERIFY(controller.retainedEventTimeRange().contains("至"));
    const auto filters = controller.diagnosticSnapshot().context.value("filters").toMap().value("eventModel").toMap();
    QVERIFY(filters.value("connectionChangesOnly").toBool());
    QVERIFY(filters.value("includeServiceEvents").toBool());
    controller.setEventSearchText({});
    controller.setEventAnomaliesOnly(true);
    QVERIFY(!controller.eventConnectionChangesOnly());
    QCOMPARE(controller.eventCount(), 0);
    controller.setEventConnectionChangesOnly(true);
    QVERIFY(!controller.eventAnomaliesOnly());
    QCOMPARE(controller.eventCount(), 5);
    controller.resetEventFilters();
    QVERIFY(!controller.eventConnectionChangesOnly());
    QVERIFY(!controller.includeServiceEvents());
    QCOMPARE(controller.eventCount(), 8);
    controller.setEventConnectionChangesOnly(true);
    controller.setIncludeServiceEvents(true);
    QCOMPARE(controller.eventCount(), 7);
    controller.resetFilters();
    QVERIFY(!controller.eventConnectionChangesOnly());
    QVERIFY(!controller.includeServiceEvents());
    controller.clearEvents();
    QVERIFY(controller.retainedEventTimeRange().isEmpty());
}

void CommunicationLogRegressionTest::relatedEventNavigationClearsFiltersAndKeepsExactScope()
{
    CommunicationLogController controller;
    controller.setBufferingLimits(50, 50, 1);
    QVERIFY(controller.enqueueEvent(eventRecord()));
    auto otherProtocol = eventRecord();
    otherProtocol.protocol = QStringLiteral("Modbus");
    QVERIFY(controller.enqueueEvent(otherProtocol));
    auto otherChannel = eventRecord();
    otherChannel.channelId = QStringLiteral("server");
    QVERIFY(controller.enqueueEvent(otherChannel));
    auto otherSession = eventRecord();
    otherSession.sessionId = QStringLiteral("session-2");
    QVERIFY(controller.enqueueEvent(otherSession));
    QVERIFY(controller.enqueueEvent(eventRecord(QStringLiteral("request-2"))));
    QVERIFY(controller.enqueueFrame(frameRecord()));
    QTRY_COMPARE(controller.eventTotalCount(), 5);
    QTRY_COMPARE(controller.frameTotalCount(), 1);
    controller.selectFrameRow(0);
    controller.setEventSearchText(QStringLiteral("680e000000"));
    controller.setEventSeverityFilter(QStringLiteral("error"));
    controller.setEventCategoryFilter(QStringLiteral("transport"));
    controller.setChannelFilter(QStringLiteral("server"));
    controller.setSessionFilter(QStringLiteral("session-2"));
    controller.setFrameSearchText(QStringLiteral("680e000000"));
    QCOMPARE(controller.eventCount(), 0);

    controller.showRelatedEvents();
    QCOMPARE(controller.eventSearchText(), QString());
    QCOMPARE(controller.eventSeverityFilter(), QString());
    QCOMPARE(controller.eventCategoryFilter(), QString());
    QCOMPARE(controller.channelFilter(), QString());
    QCOMPARE(controller.sessionFilter(), QString());
    QCOMPARE(controller.frameSearchText(), QStringLiteral("680e000000"));
    QVERIFY(controller.relatedEventsOnly());
    QCOMPARE(controller.eventCount(), 1);
    const auto *found = controller.eventModelObject()->recordAt(0);
    QVERIFY(found);
    QCOMPARE(found->protocol, QStringLiteral("IEC104"));
    QCOMPARE(found->channelId, QStringLiteral("client"));
    QCOMPARE(found->sessionId, QStringLiteral("session-1"));
    QCOMPARE(found->correlationId, QStringLiteral("request-1"));

    controller.resetEventFilters();
    QCOMPARE(controller.eventCount(), 5);
    controller.showRelatedEvents();
    QCOMPARE(controller.eventCount(), 1);
    controller.clearCorrelationFilter();
    QCOMPARE(controller.eventCount(), 5);
    controller.showRelatedEvents();
    QCOMPARE(controller.eventCount(), 1);
    controller.resetFilters();
    QCOMPARE(controller.eventCount(), 5);
}

void CommunicationLogRegressionTest::invalidRelatedEventNavigationKeepsFilters_data()
{
    QTest::addColumn<bool>("selectFrame");
    QTest::addColumn<QString>("correlation");
    QTest::addColumn<QString>("session");
    QTest::newRow("no-selection") << false << QStringLiteral("request-1") << QStringLiteral("session-1");
    QTest::newRow("no-correlation") << true << QString() << QStringLiteral("session-1");
    QTest::newRow("no-session") << true << QStringLiteral("request-1") << QString();
}

void CommunicationLogRegressionTest::invalidRelatedEventNavigationKeepsFilters()
{
    QFETCH(bool, selectFrame);
    QFETCH(QString, correlation);
    QFETCH(QString, session);
    CommunicationLogController controller;
    controller.setBufferingLimits(10, 10, 1);
    auto frame = frameRecord(correlation);
    frame.sessionId = session;
    QVERIFY(controller.enqueueFrame(frame));
    QTRY_COMPARE(controller.frameTotalCount(), 1);
    if (selectFrame)
        controller.selectFrameRow(0);
    controller.setEventSearchText(QStringLiteral("keep-search"));
    controller.setEventSeverityFilter(QStringLiteral("error"));
    controller.setEventCategoryFilter(QStringLiteral("transport"));
    controller.setChannelFilter(QStringLiteral("server"));
    controller.setSessionFilter(QStringLiteral("session-2"));
    QSignalSpy filters(&controller, &CommunicationLogController::eventFilterChanged);
    QSignalSpy views(&controller, &CommunicationLogController::viewRequested);

    controller.showRelatedEvents();
    QCOMPARE(controller.eventSearchText(), QStringLiteral("keep-search"));
    QCOMPARE(controller.eventSeverityFilter(), QStringLiteral("error"));
    QCOMPARE(controller.eventCategoryFilter(), QStringLiteral("transport"));
    QCOMPARE(controller.channelFilter(), QStringLiteral("server"));
    QCOMPARE(controller.sessionFilter(), QStringLiteral("session-2"));
    QCOMPARE(filters.count(), 0);
    QCOMPARE(views.count(), 0);
    QVERIFY(!controller.relatedEventsOnly());
    QVERIFY(!controller.errorMessage().isEmpty());
}

void CommunicationLogRegressionTest::frameIntervalBindingFollowsFiltersAndTrimming()
{
    CommunicationLogController controller;
    controller.setBufferingLimits(10, 10, 1);
    auto frame = frameRecord();
    frame.monotonicOffsetUs = 1;
    QVERIFY(controller.enqueueFrame(frame));
    frame.direction = QStringLiteral("TX");
    frame.monotonicOffsetUs = 10;
    QVERIFY(controller.enqueueFrame(frame));
    frame.direction = QStringLiteral("RX");
    frame.monotonicOffsetUs = 100;
    QVERIFY(controller.enqueueFrame(frame));
    QTRY_COMPARE(controller.frameCount(), 3);
    controller.selectFrameRow(2);
    QQmlEngine engine;
    auto details = detailBindings(engine, controller);
    QVERIFY(details);
    QCOMPARE(details->property("interval").toDouble(), 90.0);

    controller.setFrameDirectionFilter(QStringLiteral("RX"));
    QCOMPARE(details->property("interval").toDouble(), 99.0);
    controller.setFrameDirectionFilter({});
    QCOMPARE(details->property("interval").toDouble(), 90.0);
    controller.setFrameSearchText(QStringLiteral("missing"));
    QCOMPARE(details->property("interval").toDouble(), -1.0);
    controller.setFrameSearchText({});
    QCOMPARE(details->property("interval").toDouble(), 90.0);

    controller.frameModelObject()->setCapacity(1, 1);
    QCOMPARE(controller.frameTotalCount(), 1);
    QCOMPARE(details->property("interval").toDouble(), -1.0);
    frame.monotonicOffsetUs = 200;
    QVERIFY(controller.enqueueFrame(frame));
    QTRY_COMPARE(controller.selectedFrameCount(), 0);
    QCOMPARE(details->property("interval").toDouble(), -1.0);
    QVERIFY(controller.selectedFrameSummary().isEmpty());

    controller.frameModelObject()->setCapacity(3, 3);
    frame.monotonicOffsetUs = 300;
    QVERIFY(controller.enqueueFrame(frame));
    frame.monotonicOffsetUs = 400;
    QVERIFY(controller.enqueueFrame(frame));
    QTRY_COMPARE(controller.frameCount(), 3);
    controller.selectFrameRow(1);
    QCOMPARE(details->property("interval").toDouble(), 100.0);
    controller.frameModelObject()->setCapacity(1, 1);
    QCOMPARE(controller.selectedFrameCount(), 0);
    QCOMPARE(details->property("interval").toDouble(), -1.0);
    QVERIFY(controller.selectedFrameSummary().isEmpty());
}

void CommunicationLogRegressionTest::retainedFrameAssociationRefreshesFilteredRows_data()
{
    QTest::addColumn<bool>("searchOnly");
    QTest::newRow("event-correlation-filter") << false;
    QTest::newRow("correlation-search") << true;
}

void CommunicationLogRegressionTest::retainedFrameAssociationRefreshesFilteredRows()
{
    QFETCH(bool, searchOnly);
    CommunicationLogController controller;
    controller.setBufferingLimits(10, 10, 1);
    const auto frame = frameRecord({});
    QVERIFY(controller.enqueueEvent(eventRecord()));
    QVERIFY(controller.enqueueFrame(frame));
    QTRY_COMPARE(controller.eventCount(), 1);
    QTRY_COMPARE(controller.frameCount(), 1);
    controller.selectEventRow(0);
    if (searchOnly)
        controller.setFrameSearchText(QStringLiteral("request-1"));
    else
        controller.setFollowSelectedEvent(true);
    QCOMPARE(controller.frameCount(), 0);

    QVERIFY(controller.attachCorrelationToLastFrame(QStringLiteral("request-1"), frame.rawBytes,
                                                    frame.protocol, frame.channelId, frame.sessionId));
    QCOMPARE(controller.frameCount(), 1);
    QCOMPARE(controller.frameModelObject()->recordAt(0)->correlationId, QStringLiteral("request-1"));
    QCOMPARE(controller.selectedEventEvidence().value(QStringLiteral("associatedRx")).toInt(), 1);
}

void CommunicationLogRegressionTest::retainedFrameAssociationUpdatesSelectedBinding()
{
    CommunicationLogController controller;
    controller.setBufferingLimits(10, 10, 1);
    const auto frame = frameRecord({});
    QVERIFY(controller.enqueueFrame(frame));
    QTRY_COMPARE(controller.frameCount(), 1);
    controller.selectFrameRow(0);
    QQmlEngine engine;
    auto details = detailBindings(engine, controller);
    QVERIFY(details);
    QCOMPARE(details->property("correlation").toString(), QString());
    QVERIFY(controller.attachCorrelationToLastFrame(QStringLiteral("request-1"), frame.rawBytes,
                                                    frame.protocol, frame.channelId, frame.sessionId));
    QCOMPARE(controller.frameCount(), 1);
    QCOMPARE(details->property("correlation").toString(), QStringLiteral("request-1"));
    QVERIFY(controller.attachCorrelationToLastFrame(QStringLiteral("request-1"), frame.rawBytes,
                                                    frame.protocol, frame.channelId, frame.sessionId));
    QCOMPARE(controller.selectedFrameCount(), 1);
}

void CommunicationLogRegressionTest::failedFrameAssociationPreservesFilteredRows_data()
{
    QTest::addColumn<QString>("failure");
    for (const auto *failure : {"empty-correlation", "empty-bytes", "protocol", "channel", "session", "bytes", "conflict"})
        QTest::newRow(failure) << QString::fromLatin1(failure);
}

void CommunicationLogRegressionTest::failedFrameAssociationPreservesFilteredRows()
{
    QFETCH(QString, failure);
    CommunicationLogController controller;
    controller.setBufferingLimits(10, 10, 1);
    auto frame = frameRecord(failure == QStringLiteral("conflict") ? QStringLiteral("other") : QString());
    QVERIFY(controller.enqueueFrame(frame));
    QTRY_COMPARE(controller.frameCount(), 1);
    controller.setFrameSearchText(QStringLiteral("request-1"));
    QCOMPARE(controller.frameCount(), 0);
    QString correlation = QStringLiteral("request-1");
    if (failure == QStringLiteral("empty-correlation")) correlation.clear();
    if (failure == QStringLiteral("empty-bytes")) frame.rawBytes.clear();
    if (failure == QStringLiteral("protocol")) frame.protocol = QStringLiteral("Modbus");
    if (failure == QStringLiteral("channel")) frame.channelId = QStringLiteral("server");
    if (failure == QStringLiteral("session")) frame.sessionId = QStringLiteral("session-2");
    if (failure == QStringLiteral("bytes")) frame.rawBytes.append('\0');
    QSignalSpy countChanges(&controller, &CommunicationLogController::countsChanged);
    QVERIFY(!controller.attachCorrelationToLastFrame(correlation, frame.rawBytes,
                                                     frame.protocol, frame.channelId, frame.sessionId));
    QCOMPARE(controller.frameCount(), 0);
    QCOMPARE(countChanges.count(), 0);
    QCOMPARE(controller.frameModelObject()->retainedRecords().at(0).correlationId,
             failure == QStringLiteral("conflict") ? QStringLiteral("other") : QString());
}

void CommunicationLogRegressionTest::acknowledgesOnlyRequestedRecordKinds()
{
    CommunicationLogController controller;
    controller.setPaused(true);
    QVERIFY(controller.enqueueEvent(eventRecord()));
    QVERIFY(controller.enqueueFrame(frameRecord()));
    QSignalSpy changes(&controller, &CommunicationLogController::pendingStateChanged);
    controller.acknowledgePendingCounts(false, false);
    QCOMPARE(controller.newEventCount(), quint64(1));
    QCOMPARE(controller.newFrameCount(), quint64(1));
    QCOMPARE(changes.count(), 0);
    controller.acknowledgePendingCounts(true, false);
    QCOMPARE(controller.newEventCount(), quint64(0));
    QCOMPARE(controller.newFrameCount(), quint64(1));
    QVERIFY(controller.enqueueEvent(eventRecord()));
    controller.acknowledgePendingCounts(false, true);
    QCOMPARE(controller.newEventCount(), quint64(1));
    QCOMPARE(controller.newFrameCount(), quint64(0));
    controller.acknowledgePendingCounts();
    QCOMPARE(controller.newEventCount(), quint64(0));
    QCOMPARE(controller.newFrameCount(), quint64(0));
}

QTEST_MAIN(CommunicationLogRegressionTest)
#include "communicationlogregressionstest.moc"
