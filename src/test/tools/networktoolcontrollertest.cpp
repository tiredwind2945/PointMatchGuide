#include "tools/networktool/ui/networktoolcontroller.h"

#include <QSignalSpy>
#include <QtTest>

using namespace NetworkTool;

class NetworkToolControllerTest : public QObject
{
    Q_OBJECT

private slots:
    void rejectsMissingInterfaceSelection();
    void exposesCaptureValidationAsErrorState();
    void emitsRouteResultForNumericTarget();
    void rejectsInvalidDiagnosisPingParameters();
    void normalizesPersistedSettingsBounds();
};

void NetworkToolControllerTest::rejectsMissingInterfaceSelection()
{
    NetworkToolController controller;
    QSignalSpy finishedSpy(&controller, &NetworkToolController::operationFinished);

    InterfaceProbeRequest request;
    request.target = QStringLiteral("192.168.1.10");
    request.type = InterfaceProbeType::Ping;
    controller.startInterfaceProbe(request);

    QCOMPARE(finishedSpy.size(), 1);
    const OperationResult result = qvariant_cast<OperationResult>(finishedSpy.first().first());
    QCOMPARE(result.task, TaskType::InterfaceProbe);
    QVERIFY(!result.success);
    QCOMPARE(result.summary, QStringLiteral("请选择网卡"));
}

void NetworkToolControllerTest::exposesCaptureValidationAsErrorState()
{
    NetworkToolController controller;
    QSignalSpy stateSpy(&controller, &NetworkToolController::stateChanged);
    QSignalSpy finishedSpy(&controller, &NetworkToolController::operationFinished);

    PacketCaptureRequest request;
    request.interfaceId = QStringLiteral("test-interface");
    request.filter = QStringLiteral("tcp port 2404\ninvalid");
    controller.startPacketCapture(request);

    QCOMPARE(finishedSpy.size(), 1);
    const OperationResult result = qvariant_cast<OperationResult>(finishedSpy.first().first());
    QVERIFY(!result.success);
    QCOMPARE(result.task, TaskType::PacketCapture);
    QVERIFY(!stateSpy.isEmpty());
    QCOMPARE(qvariant_cast<ToolState>(stateSpy.last().first()), ToolState::Error);
}

void NetworkToolControllerTest::emitsRouteResultForNumericTarget()
{
    NetworkToolController controller;
    QSignalSpy routeSpy(&controller, &NetworkToolController::routeAnalysisReady);
    QSignalSpy runningSpy(&controller, &NetworkToolController::taskRunningChanged);

    controller.requestRouteAnalysis(QStringLiteral("192.168.1.10"));

    QCOMPARE(routeSpy.size(), 1);
    const RouteAnalysisResult result = qvariant_cast<RouteAnalysisResult>(routeSpy.first().first());
    QCOMPARE(result.target, QStringLiteral("192.168.1.10"));
    QVERIFY(!result.valid);
    QCOMPARE(runningSpy.size(), 2);
    QCOMPARE(runningSpy.first().at(1).toBool(), true);
    QCOMPARE(runningSpy.last().at(1).toBool(), false);
}

void NetworkToolControllerTest::rejectsInvalidDiagnosisPingParameters()
{
    NetworkToolController controller;
    QSignalSpy finishedSpy(&controller, &NetworkToolController::operationFinished);
    QSignalSpy diagnosisSpy(&controller, &NetworkToolController::diagnosisReady);

    DiagnosisRequest request;
    request.target = QStringLiteral("192.168.1.10");
    request.pingCount = 0;
    controller.startDiagnosis(request);

    QCOMPARE(finishedSpy.size(), 1);
    const OperationResult result = qvariant_cast<OperationResult>(finishedSpy.first().first());
    QCOMPARE(result.task, TaskType::Diagnosis);
    QVERIFY(!result.success);
    QCOMPARE(diagnosisSpy.size(), 0);

    request.pingCount = 4;
    request.scenario = Scenario::Custom;
    controller.startDiagnosis(request);
    QCOMPARE(finishedSpy.size(), 2);
    const OperationResult customResult = qvariant_cast<OperationResult>(finishedSpy.last().first());
    QVERIFY(!customResult.success);
    QVERIFY(customResult.summary.contains(QStringLiteral("仅支持")));
}

void NetworkToolControllerTest::normalizesPersistedSettingsBounds()
{
    NetworkToolController controller;
    const NetworkToolSettings original = controller.settings();
    NetworkToolSettings settings;
    settings.pingCount = -1;
    settings.pingTimeoutMs = 1;
    settings.tcpTimeoutMs = 1;
    settings.logMaxEntries = -1;
    controller.setSettings(settings);

    const NetworkToolSettings normalized = controller.settings();
    QCOMPARE(normalized.pingCount, 1);
    QCOMPARE(normalized.pingTimeoutMs, 100);
    QCOMPARE(normalized.tcpTimeoutMs, 500);
    QCOMPARE(normalized.logMaxEntries, 100);
    controller.setSettings(original);
}

QTEST_APPLESS_MAIN(NetworkToolControllerTest)
#include "networktoolcontrollertest.moc"
