#pragma once

#include <QString>
#include <QStringList>
#include <QVector>

namespace Iec61850Triage {
enum class Applicability { Holds, DoesNotHold, Insufficient };
enum class Severity { Info, Warning, Critical };
struct Input {
    QString serviceState;
    QString serviceError;
    bool targetSelected = false;
    bool legConfigured = false;
    bool legHasServiceIp = false;
    int activeSessions = 0;
    bool sessionSelected = false;
    bool sessionActive = false;
    bool sessionDisconnectObserved = false;
    int observedRcbCount = 0;
    int enabledRcbCount = 0;
    quint64 submittedCount = 0;
    QString lastSubmittedAt;
};
struct Step { QString state; QString text; };
struct Verdict {
    QString sceneKey;
    Applicability applicability = Applicability::Insufficient;
    Severity severity = Severity::Info;
    QString headline;
    QString reason;
    QStringList actions;
    QVector<Step> steps;
    QString boundary;
};
QStringList sceneKeys();
QString sceneTitle(const QString &key);
Verdict evaluate(const Input &input);
Verdict evaluateScene(const QString &key, const Input &input);
}
