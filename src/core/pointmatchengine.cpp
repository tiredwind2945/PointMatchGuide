#include "pointmatchengine.h"
#include "logging/logcategories.h"

#include "simu104controller.h"
#include "simu61850controller.h"
#include "dbmanager.h"
#include "ptmverifier.h"

PointMatchEngine::PointMatchEngine(Simu104Controller *simu104,
                                   Simu61850Controller *simu61850,
                                   QObject *parent)
    : QObject(parent)
    , m_simu104(simu104)
    , m_simu61850(simu61850)
{
    m_timeoutTimer.setSingleShot(true);
    connect(&m_timeoutTimer, &QTimer::timeout, this, &PointMatchEngine::onTimeout);

    if (m_simu104) {
        connect(m_simu104, &Simu104Controller::yxReceived,
                this, &PointMatchEngine::on104YxReceived);
        connect(m_simu104, &Simu104Controller::ycReceived,
                this, &PointMatchEngine::on104YcReceived);
    }
    if (m_simu61850) {
        connect(m_simu61850, &Simu61850Controller::mmsWriteReceived,
                this, &PointMatchEngine::onMmsWriteReceived);
    }
}

bool PointMatchEngine::isLinkReady() const
{
    return m_simu104 && m_simu104->isClientConnected()
        && m_simu61850 && m_simu61850->isServerRunning();
}

// ================= 执行调度 =================

void PointMatchEngine::start(int projectId, const QString &scope, int typeFilter,
                             double testValue)
{
    if (m_running) return;
    buildTasks(projectId, scope, typeFilter);
    if (m_tasks.isEmpty()) {
        emit finished(0, 0, 0);
        return;
    }

    m_cfg = DBManager::instance().loadPointMatchConfig(projectId);
    m_testValue = testValue;
    m_running = true;
    m_paused = false;
    m_index = 0;
    m_pass = m_fail = 0;
    qCInfo(logPtm, "开始对点 点数=%d 范围=%s 类型=%d 测试值=%f",
           m_tasks.size(), qUtf8Printable(scope), typeFilter, testValue);
    startNext();
}

void PointMatchEngine::retest(int projectId, int mappingId, double testValue)
{
    if (m_running) return;
    const auto mappings = DBManager::instance().loadPointMappings(projectId);
    for (const auto &m : mappings) {
        if (m.id != mappingId) continue;
        PtmTask t;
        if (!buildTaskFromMapping(m, t)) return;
        m_cfg = DBManager::instance().loadPointMatchConfig(projectId);
        m_testValue = testValue;
        m_tasks = { t };
        m_running = true;
        m_paused = false;
        m_index = 0;
        m_pass = m_fail = 0;
        startNext();
        return;
    }
}

void PointMatchEngine::buildTasks(int projectId, const QString &scope, int typeFilter)
{
    m_tasks.clear();
    const auto mappings = DBManager::instance().loadPointMappings(projectId);

    for (const auto &m : mappings) {
        if (scope == "AUTO" && m.mappingStatus != "AUTO") continue;
        if (scope == "MANUAL" && m.mappingStatus != "MANUAL") continue;
        if (scope == "UNMAPPED" && m.mappingStatus != "UNMAPPED") continue;
        if (scope == "UNTESTED" && m.checkStatus != "UNTESTED") continue;
        if (scope == "FAILED"
            && m.checkStatus != "FAIL" && m.checkStatus != "TIMEOUT") continue;

        const int type = m.masterPointType != 0 ? m.masterPointType : m.scdPointType;
        if (typeFilter != 0 && type != typeFilter) continue;

        PtmTask t;
        if (buildTaskFromMapping(m, t))
            m_tasks.append(t);
    }
}

bool PointMatchEngine::buildTaskFromMapping(const PointMappingRecord &m, PtmTask &t) const
{
    const int type = m.masterPointType != 0 ? m.masterPointType : m.scdPointType;
    if (type < 1 || type > 4) return false;              // 遥信/遥测/遥控/遥调
    if (m.scdReference.isEmpty() || m.masterIoa <= 0) return false;

    t.mappingId  = m.id;
    t.pointType  = type;
    t.name       = !m.masterPointName.isEmpty() ? m.masterPointName : m.rcdPointName;
    t.iedName    = m.iedName;
    t.scdRef     = m.scdReference;
    t.masterIoa  = m.masterIoa;
    t.ratio      = m.masterRatio > 0 ? m.masterRatio : 1.0;
    return true;
}

void PointMatchEngine::stop()
{
    if (!m_running) return;
    m_timeoutTimer.stop();
    m_running = false;
    m_paused = false;
    qCInfo(logPtm, "对点完成 总=%d 通过=%d 失败=%d", m_total, m_pass, m_fail);
    emit finished(m_total, m_pass, m_fail);
}

void PointMatchEngine::pause()
{
    if (m_running && !m_paused) {
        m_paused = true;
        m_timeoutTimer.stop();
    }
}

void PointMatchEngine::resume()
{
    if (!m_paused) return;
    m_paused = false;
    // 下行命令（遥控/遥调）继续时不再重发，避免对现场设备重复执行控制命令
    if (m_running && !m_received && !isDownlink()) {
        // 重发一个变化值（YX 交替反向、YC/YT 步进+1），
        // 避免对端对"相同值"不重复上送导致等待卡死
        sendCurrent();
    }
}

bool PointMatchEngine::link104Connected() const
{
    return m_simu104 && m_simu104->isClientConnected();
}

bool PointMatchEngine::serverRunning() const
{
    return m_simu61850 && m_simu61850->isServerRunning();
}

int PointMatchEngine::serverClientCount() const
{
    return m_simu61850 ? m_simu61850->clientCount() : 0;
}

int PointMatchEngine::serverReportCount() const
{
    return m_simu61850 ? m_simu61850->reportCount() : 0;
}

void PointMatchEngine::startNext()
{
    if (!m_running || m_index >= m_tasks.size()) {
        m_running = false;
        qCInfo(logPtm, "对点完成 总=%d 通过=%d 失败=%d", m_total, m_pass, m_fail);
        emit finished(m_total, m_pass, m_fail);
        return;
    }

    m_current = m_tasks[m_index];
    m_total = m_tasks.size();
    m_attempt = 0;
    m_received = false;
    emit pointStarted(m_index + 1, m_total, m_current.name);
    sendCurrent();
}

void PointMatchEngine::sendCurrent()
{
    m_attempt++;
    m_sentAt = QDateTime::currentDateTime();

    if (m_current.pointType == PointType::YX) {
        // 遥信：交替置合/分，保证每次都有变位事件
        const bool on = (m_attempt % 2 == 1);
        m_sentText = on ? "合" : "分";
        m_simu61850->simulateYX(m_current.scdRef, on);
    } else if (m_current.pointType == PointType::YC) {
        // 遥测（上行）：发送主站期望的一次值 E，装置按变比反算二次值 E/ratio
        const double primary = m_testValue + (m_attempt - 1);
        m_sentText = QString::number(primary, 'f', 2);
        m_simu61850->simulateYC(m_current.scdRef, primary / m_current.ratio);
    } else if (m_current.pointType == PointType::YK) {
        // 遥控（下行）：交替控合/控分，预置→执行
        const bool close = (m_attempt % 2 == 1);
        m_sentText = close ? "控合" : "控分";
        if (!m_simu104->sendRemoteControl(m_current.masterIoa, close)) {
            // 104 未连接：直接判失败并记录原因，避免静默等待超时
            finishCurrent("FAIL", m_sentText, QString(), 0.0, "104未连接或命令发送失败");
            return;
        }
    } else {
        // 遥调（下行）：预置→执行设定值
        const double v = m_testValue + (m_attempt - 1);
        m_sentText = QString::number(v, 'f', 2);
        if (!m_simu104->sendSetpoint(m_current.masterIoa, v)) {
            // 104 未连接：直接判失败并记录原因，避免静默等待超时
            finishCurrent("FAIL", m_sentText, QString(), 0.0, "104未连接或命令发送失败");
            return;
        }
    }

    m_timeoutTimer.start(m_cfg.timeoutMs);
}

// ================= 接收与判定 =================

void PointMatchEngine::on104YxReceived(quint32 ioa, bool value, quint8 quality,
                                       const QDateTime &ts)
{
    if (!m_running || m_paused || m_received) return;
    if (static_cast<int>(ioa) != m_current.masterIoa) return;   // 忽略其他 IOA

    m_received = true;
    m_timeoutTimer.stop();

    const QString recvText = value ? "合" : "分";
    const bool ok = PtmVerifier::verifyYX(m_sentText == "合", value, quality,
                                          m_cfg.requireQualityGood);
    if (ok && !timeOk(ts)) {
        finishCurrent("FAIL", m_sentText, recvText, 0.0, "时标超差");
    } else if (ok) {
        finishCurrent("PASS", m_sentText, recvText, 0.0, QString());
    } else if (m_attempt <= m_cfg.retryCount) {
        m_received = false;
        sendCurrent();   // 值/品质不满足 → 重试
    } else {
        finishCurrent("FAIL", m_sentText, recvText, 0.0, "值不一致或品质无效");
    }
}

void PointMatchEngine::on104YcReceived(quint32 ioa, float value, quint8 quality,
                                       const QDateTime &ts)
{
    if (!m_running || m_paused || m_received) return;
    if (static_cast<int>(ioa) != m_current.masterIoa) return;

    m_received = true;
    m_timeoutTimer.stop();

    double err = 0.0;
    const double sent = m_sentText.toDouble();
    const bool ok = PtmVerifier::verifyYC(sent, value, m_cfg.ycErrorThresholdPct,
                                          quality, m_cfg.requireQualityGood, &err);
    if (ok && !timeOk(ts)) {
        finishCurrent("FAIL", m_sentText, QString::number(value, 'f', 2), err, "时标超差");
    } else if (ok) {
        finishCurrent("PASS", m_sentText, QString::number(value, 'f', 2), err, QString());
    } else if (m_attempt <= m_cfg.retryCount) {
        m_received = false;
        sendCurrent();
    } else {
        finishCurrent("FAIL", m_sentText, QString::number(value, 'f', 2), err,
                      "值超差或品质无效");
    }
}

void PointMatchEngine::onMmsWriteReceived(const QString &ref, const QVariant &value)
{
    if (!m_running || m_paused || m_received) return;
    if (ref != m_current.scdRef) return;   // 忽略其他点

    m_received = true;
    m_timeoutTimer.stop();

    if (m_current.pointType == PointType::YK) {
        // 遥控：比对控合/控分（下行无品质语义）
        const bool sent = (m_sentText == "控合");
        const bool recv = value.toBool();
        const QString recvText = recv ? "控合" : "控分";
        if (sent == recv) {
            finishCurrent("PASS", m_sentText, recvText, 0.0, QString());
        } else {
            // 下行命令不重试：避免对现场设备重复执行遥控/遥调
            finishCurrent("FAIL", m_sentText, recvText, 0.0, "控合/控分不一致");
        }
    } else {
        // 遥调：比对设定值误差
        double err = 0.0;
        const double sent = m_sentText.toDouble();
        const double recv = value.toDouble();
        // 遥调下发一次值，装置应收二次值 = 一次/变比
        const double expect = sent / m_current.ratio;
        const bool ok = PtmVerifier::verifyYC(expect, recv, m_cfg.ycErrorThresholdPct,
                                              0, false, &err);
        if (ok) {
            finishCurrent("PASS", m_sentText, QString::number(recv, 'f', 2), err, QString());
        } else {
            // 下行命令不重试：避免对现场设备重复执行遥控/遥调
            finishCurrent("FAIL", m_sentText, QString::number(recv, 'f', 2), err,
                          "设定值超差");
        }
    }
}

void PointMatchEngine::onTimeout()
{
    if (!m_running || m_paused || m_received) return;
    // 下行命令（遥控/遥调）超时不重试：重发"选择+执行"可能对现场设备重复执行
    if (!isDownlink() && m_attempt <= m_cfg.retryCount) {
        sendCurrent();
    } else {
        finishCurrent("TIMEOUT", m_sentText, QString(), 0.0, "等待接收超时");
    }
}

void PointMatchEngine::finishCurrent(const QString &status, const QString &sent,
                                     const QString &recv, double error, const QString &reason)
{
    PtmResult r;
    r.mappingId = m_current.mappingId;
    r.name = m_current.name;
    r.ioa = m_current.masterIoa;
    r.ref = m_current.scdRef;
    r.status = status;
    r.sent = sent;
    r.recv = recv;
    r.error = error;
    r.reason = reason;

    if (status == "PASS") m_pass++; else m_fail++;
    saveResult(r);
    emit pointFinished(r);

    m_index++;
    startNext();
}

void PointMatchEngine::saveResult(const PtmResult &r)
{
    DBManager::instance().updateMappingTestResult(
        r.mappingId, r.status, r.sent, r.recv, r.error);
}

bool PointMatchEngine::timeOk(const QDateTime &ts) const
{
    if (!ts.isValid())
        return true;   // 帧内无时标：不判失败
    return qAbs(m_sentAt.msecsTo(ts)) <= m_cfg.timeToleranceSec * 1000;
}
