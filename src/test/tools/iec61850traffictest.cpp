#include <powercomm/iec61850/iec61850server.h>
#include "ported61850server.h"
#include "servertrafficbuffer.h"
#include "mmseventgate.h"
#include <QSemaphore>
#include <QSignalSpy>
#include <QTest>
#include <QTimer>
#include <atomic>
#include <thread>

using namespace PowerComm::Iec61850;

class Iec61850TrafficTest final : public QObject
{
    Q_OBJECT
private slots:
    void actualFacadeDoesNotQueuePerFrame();
    void legacySignalsKeepFullPayload();
    void boundsGiAndDisconnect();
    void classifiesFrameFunctions();
    void pendingWakeupWaitsForConsumption();
};

void Iec61850TrafficTest::actualFacadeDoesNotQueuePerFrame()
{
    // 仅构造门面/Worker，绝不启动协议监听；通过真实 backend 信号进入生产连接链。
    Iec61850Server server;
    auto *backend = dynamic_cast<Ported61850Server *>(MMSServer::Instance());
    QVERIFY(backend);
    server.setBatchedMonitoringEnabled(true);
    QSignalSpy raw(&server, &Iec61850Server::frameSent);
    QSignalSpy reports(&server, &Iec61850Server::reportSubmitted);
    quint64 received = 0, sent = 0, submitted = 0;
    int batches = 0, heartbeats = 0;
    bool bounded = true;
    connect(&server, &Iec61850Server::trafficSnapshot, this, [&](const ServerTrafficSnapshot &s) {
        ++batches;
        sent += s.sentFrames;
        received += s.receivedFrames;
        bounded &= s.frames.size() <= Internal::ServerTrafficBuffer::MaxFrames;
        for (const auto &r : s.reports)
            submitted += r.submittedCount;
    });
    QTimer heartbeat;
    heartbeat.setInterval(10);
    connect(&heartbeat, &QTimer::timeout, this, [&] { ++heartbeats; });
    heartbeat.start();
    QSemaphore done;
    constexpr int Count = 50000;
    QVERIFY(QMetaObject::invokeMethod(backend, [backend, &done, Count] {
        const QByteArray payload(4096, 'x');
        for (int i = 0; i < Count; ++i) {
            emit backend->frameSent(payload);
            emit backend->frameReceived(payload);
            emit backend->reportSubmitted(1 + i % 10, "remote", "local", "IED", "A", "RCB");
            if (i % 100 == 0)
                QThread::msleep(1); // 持续生产约半秒，允许验证生产期间 UI 心跳。
        }
        done.release();
    }, Qt::QueuedConnection));
    // 不消费 GUI 事件一小段时间，模拟用户操作；缓存必须在这之前就有界。
    QThread::msleep(80);
    const bool producerFinished = [&] {
        QElapsedTimer deadline;
        deadline.start();
        while (!done.available() && deadline.elapsed() < 10000)
            QTest::qWait(10);
        return done.available() > 0;
    }();
    // 总是先等待生产者离开引用局部变量的回调，再执行可能提前返回的断言。
    QVERIFY(server.shutdownAndWait(10000));
    QVERIFY(producerFinished);
    QTRY_COMPARE(sent, quint64(Count));
    QCOMPARE(received, quint64(Count));
    QCOMPARE(submitted, quint64(Count));
    QCOMPARE(raw.count(), 0);
    QCOMPARE(reports.count(), 0);
    QVERIFY(bounded);
    QVERIFY(batches < 50);
    QVERIFY(heartbeats > 5);
    qInfo() << "actual backend: 100000 frames / 50000 report notifications; GUI batches:"
            << batches << "heartbeats:" << heartbeats;
}

void Iec61850TrafficTest::legacySignalsKeepFullPayload()
{
    Iec61850Server server;
    auto *backend = dynamic_cast<Ported61850Server *>(MMSServer::Instance());
    QVERIFY(backend);
    QSignalSpy raw(&server, &Iec61850Server::frameSent);
    QSignalSpy reports(&server, &Iec61850Server::reportSubmitted);
    const QByteArray payload(4096, 'a');
    QVERIFY(QMetaObject::invokeMethod(backend, [backend, payload] {
        emit backend->frameSent(payload);
        emit backend->reportSubmitted(7, "remote", "local", "IED", "B", "RCB");
    }, Qt::QueuedConnection));
    QTRY_COMPARE(raw.size(), 1);
    QCOMPARE(raw.first().first().toByteArray(), payload);
    QTRY_COMPARE(reports.size(), 1);
    const auto dispatch = qvariant_cast<ReportDispatchInfo>(reports.first().first());
    QCOMPARE(dispatch.association.associationId, quint64(7));
    QCOMPARE(dispatch.reportReference, QStringLiteral("RCB"));
    QVERIFY(server.shutdownAndWait(2000));
}

void Iec61850TrafficTest::boundsGiAndDisconnect()
{
    Internal::ServerTrafficBuffer buffer;
    QVERIFY(!buffer.recordFrame("legacy", true));
    buffer.setEnabled(true);
    for (int i = 0; i < 1000; ++i)
        QVERIFY(buffer.recordFrame(QByteArray(65536, char(i)), true));
    auto snapshot = buffer.take();
    QCOMPARE(snapshot.frames.size(), Internal::ServerTrafficBuffer::MaxFrames);
    QCOMPARE(snapshot.omittedPreviews, quint64(1000 - Internal::ServerTrafficBuffer::MaxFrames));
    QCOMPARE(snapshot.frames.last().originalBytes, 65536);
    QCOMPARE(snapshot.frames.last().data.size(), 512);
    buffer.beginGi("R1");
    buffer.beginGi("R2");
    buffer.recordFrame("GI1", true);
    buffer.endGi("R1");
    buffer.recordFrame("GI2", false);
    buffer.endGi("R2");
    buffer.recordFrame("normal", false);
    buffer.recordReport({1, {}, {}, "IED", {}});
    buffer.forgetAssociation(1);
    snapshot = buffer.take();
    QCOMPARE(snapshot.frames.size(), 3);
    QCOMPARE(snapshot.omittedPreviews, quint64(0));
    QCOMPARE(snapshot.frames.at(0).function, TrafficFrameFunction::GeneralInterrogation);
    QCOMPARE(snapshot.frames.at(1).function, TrafficFrameFunction::GeneralInterrogation);
    QCOMPARE(snapshot.frames.at(2).function, TrafficFrameFunction::Unknown);
    QVERIFY(snapshot.reports.isEmpty());
    QVERIFY(buffer.take().frames.isEmpty());
    buffer.setEnabled(false);
    QVERIFY(!buffer.recordReport({1, {}, {}, "IED", {}}));
}

void Iec61850TrafficTest::classifiesFrameFunctions()
{
    const auto wrapMms = [](const QByteArray &pdu) {
        QByteArray frame = QByteArray::fromHex("020103a0");
        frame.append(char(pdu.size()));
        frame.append(pdu);
        return frame;
    };
    Internal::ServerTrafficBuffer buffer;
    buffer.setEnabled(true);
    QVERIFY(buffer.recordFrame(wrapMms(QByteArray::fromHex("a300")), true));
    QVERIFY(buffer.recordFrame(wrapMms(QByteArray::fromHex("a005020101a400")), false));
    QVERIFY(buffer.recordFrame(wrapMms(QByteArray::fromHex("a105020101a500")), true));
    QVERIFY(buffer.recordFrame("RCB$RptEna", false));
    QVERIFY(buffer.recordFrame("CSWI1$Oper", false));
    buffer.beginGi(QStringLiteral("IED/LLN0.RP.RCB"));
    QVERIFY(buffer.recordFrame(wrapMms(QByteArray::fromHex("a300")), true));
    buffer.endGi(QStringLiteral("IED/LLN0.RP.RCB"));

    const auto frames = buffer.take().frames;
    QCOMPARE(frames.size(), 6);
    QCOMPARE(frames.at(0).function, TrafficFrameFunction::DataChange);
    QCOMPARE(frames.at(1).function, TrafficFrameFunction::Read);
    QCOMPARE(frames.at(2).function, TrafficFrameFunction::Write);
    QCOMPARE(frames.at(3).function, TrafficFrameFunction::ReportControl);
    QCOMPARE(frames.at(4).function, TrafficFrameFunction::Control);
    QCOMPARE(frames.at(5).function, TrafficFrameFunction::GeneralInterrogation);
}

void Iec61850TrafficTest::pendingWakeupWaitsForConsumption()
{
    MmsEventGate gate;
    std::atomic<int> notifications{0};
    std::atomic<bool> resumedImmediately{false};
    std::thread producer([&] {
        bool immediate = false;
        while (gate.waitForTurn(immediate) && gate.arm()) {
            if (notifications.fetch_add(1) > 0)
                resumedImmediately = immediate;
        }
    });
    QTest::qWait(100);
    const int beforeConsume = notifications;
    gate.complete(true); // 协议处理达预算，有积压时下批不再等待 socket 超时。
    QTest::qWait(100);
    const int afterConsume = notifications;
    gate.setStopped(true); // 等在条件变量上的生产线程必须能立即退出。
    producer.join();
    QCOMPARE(beforeConsume, 1);
    QCOMPARE(afterConsume, 2);
    QVERIFY(resumedImmediately);
    gate.complete(false); // 消费停机前残留的安全回调。
    gate.setStopped(false);
    bool immediate = true;
    QVERIFY(gate.waitForTurn(immediate));
    QVERIFY(!immediate);
    QVERIFY(gate.arm());
    QVERIFY(!gate.arm());
    gate.complete(false);
}

QTEST_GUILESS_MAIN(Iec61850TrafficTest)
#include "iec61850traffictest.moc"
