#include "simulation/iec61850triage.h"

#include <QtTest>

using namespace Iec61850Triage;

class Iec61850TriageTest : public QObject
{
    Q_OBJECT
private slots:
    void serviceStates()
    {
        Input input;
        input.serviceState = "stopped";
        QCOMPARE(evaluate(input).sceneKey, QString("service"));
        QCOMPARE(evaluate(input).applicability, Applicability::Holds);
        input.serviceState = "failed";
        input.serviceError = "bind failed";
        QCOMPARE(evaluate(input).reason, input.serviceError);
        QCOMPARE(evaluate(input).severity, Severity::Critical);
        input.serviceState = "starting";
        QCOMPARE(evaluate(input).applicability, Applicability::Insufficient);
        input.serviceState = "running";
        QCOMPARE(evaluateScene("service", input).applicability, Applicability::DoesNotHold);
    }

    void accessRequiresSpecificTarget()
    {
        Input input; input.serviceState = "running";
        QCOMPARE(evaluate(input).applicability, Applicability::Insufficient);
        input.targetSelected = true;
        QCOMPARE(evaluate(input).applicability, Applicability::Insufficient); // disabled leg
        input.legConfigured = true;
        auto noAddress = evaluate(input);
        QCOMPARE(noAddress.applicability, Applicability::Insufficient);
        QVERIFY(noAddress.headline.contains("服务"));
        input.legHasServiceIp = true;
        auto verdict = evaluate(input);
        QCOMPARE(verdict.sceneKey, QString("access"));
        QCOMPARE(verdict.applicability, Applicability::Holds);
        QVERIFY(verdict.reason.contains("不能证明"));
        input.serviceState = "stopped";
        QCOMPARE(evaluateScene("access", input).applicability, Applicability::Insufficient);
        input.serviceState = "running";
        input.activeSessions = 2;
        QCOMPARE(evaluateScene("access", input).applicability, Applicability::DoesNotHold);
    }

    void rcbEvidenceAndEndedSession()
    {
        Input input; input.serviceState = "running"; input.targetSelected = true;
        input.legConfigured = true; input.legHasServiceIp = true; input.activeSessions = 1; input.sessionSelected = true;
        input.sessionActive = true;
        QCOMPARE(evaluateScene("rcb", input).applicability, Applicability::Insufficient);
        input.observedRcbCount = 2;
        QCOMPARE(evaluate(input).sceneKey, QString("rcb"));
        QCOMPARE(evaluate(input).applicability, Applicability::Holds);
        QVERIFY(evaluate(input).reason.contains("不是完整"));
        input.enabledRcbCount = 1;
        QCOMPARE(evaluateScene("rcb", input).applicability, Applicability::Insufficient);
        QCOMPARE(evaluateScene("rcb", input).steps.at(3).state, QString("observed"));
        input.enabledRcbCount = 2;
        QCOMPARE(evaluateScene("rcb", input).applicability, Applicability::Insufficient);
        input.sessionActive = false;
        QCOMPARE(evaluate(input).sceneKey, QString("disconnect"));
        QCOMPARE(evaluate(input).applicability, Applicability::Insufficient);
        input.sessionDisconnectObserved = true;
        QCOMPARE(evaluate(input).applicability, Applicability::Holds);
        QVERIFY(evaluate(input).reason.contains("未知"));
        input.sessionSelected = false;
        QCOMPARE(evaluateScene("disconnect", input).applicability, Applicability::Insufficient);
    }

    void reportDoesNotProveDelivery()
    {
        Input input; input.serviceState = "running"; input.targetSelected = true;
        input.legConfigured = true; input.legHasServiceIp = true; input.activeSessions = 1; input.sessionSelected = true;
        input.sessionActive = true;
        auto verdict = evaluate(input);
        QCOMPARE(verdict.sceneKey, QString("report"));
        QCOMPARE(verdict.applicability, Applicability::Insufficient);
        QVERIFY(verdict.reason.contains("不能直接判定故障"));
        input.submittedCount = 3; input.lastSubmittedAt = "14:32:10";
        verdict = evaluate(input);
        QCOMPARE(verdict.applicability, Applicability::DoesNotHold);
        QVERIFY(verdict.reason.contains("3")); QVERIFY(verdict.reason.contains("14:32:10"));
        QVERIFY(verdict.boundary.contains("不能证明对端收到"));
        input.sessionSelected = false;
        verdict = evaluateScene("report", input);
        QCOMPARE(verdict.applicability, Applicability::Insufficient);
        QVERIFY(!verdict.reason.contains("14:32:10"));
    }

    void scenesProvideEvidenceBoundaries()
    {
        const auto keys = sceneKeys();
        QCOMPARE(keys.size(), 6);
        for (const auto &key : keys) {
            QVERIFY(!sceneTitle(key).isEmpty());
            const auto verdict = evaluateScene(key, Input{});
            QCOMPARE(verdict.sceneKey, key);
            QVERIFY(!verdict.headline.isEmpty());
            QVERIFY(!verdict.steps.isEmpty());
            QVERIFY(verdict.boundary.contains("可能被清空或淘汰"));
        }
    }
};

QTEST_APPLESS_MAIN(Iec61850TriageTest)
#include "iec61850triagetest.moc"
