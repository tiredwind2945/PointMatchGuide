#include "simulation/ui/simu61850controller.h"

#include "integration/powercomm/dataparsers.h"
#include "simulation/models/simu61850model.h"

#include <QThread>
#include <QTimer>
#include <powercomm/iec61850/gse/goosebuilder.h>
#include <powercomm/iec61850/gse/gooseengine.h>

using namespace PowerComm::Iec61850::Goose;

void Simu61850Controller::startGoose(bool gooseEnabled, const QString &netcard)
{
    // 重入保护：GOOSE 正在运行时直接忽略，避免重复创建引擎或重复打开原始套接字。
    if (m_goose) {
        if (m_gooseRunning) {
            appendEvent("GOOSE: 已在运行，忽略重复启动");
            return;
        }
        stopGoose();
        if (m_goose) {
            appendEvent("GOOSE: 旧引擎仍在清理，暂不重复启动");
            return;
        }
    }
    if (!gooseEnabled) {
        appendEvent("GOOSE: 协议配置未启用 GOOSE，跳过");
        return;
    }
    if (m_scdFile.isEmpty()) {
        appendEvent("GOOSE: 未配置 SCD 文件，跳过");
        return;
    }

    // SCD 文件未变化时复用解析结果，避免重复解析大型 DOM。
    QVector<GseControl> controls;
    CommunicationInfo communication;
    if (m_cachedScdFile == m_scdFile) {
        controls = m_cachedGcb;
        communication = m_cachedComm;
    } else {
        ScdParser parser;
        if (!parser.parse(m_scdFile)) {
            appendEvent("GOOSE: SCD 解析失败，跳过");
            return;
        }
        controls = parser.gseControls();
        communication = parser.communication();
        m_cachedScdFile = m_scdFile;
        m_cachedGcb = controls;
        m_cachedComm = communication;
    }
    if (controls.isEmpty()) {
        appendEvent("GOOSE: SCD 中未发现 GOOSE 控制块，跳过");
        return;
    }

    const auto buildResult = buildGooseChannels(controls, communication);
    m_gooseChannels = buildResult.channels;
    if (m_gooseChannels.isEmpty()) {
        appendEvent("GOOSE: 无可用 GOOSE 控制块，跳过");
        return;
    }

    const QString sourceMac = interfaceMacAddress(netcard);
    const QString effectiveSourceMac = sourceMac.isEmpty()
        ? QStringLiteral("02-00-00-00-00-01")
        : sourceMac;

    auto *engine = new GooseEngine;
    auto *thread = new QThread(this);
    engine->moveToThread(thread);
    connect(thread, &QThread::finished, engine, &QObject::deleteLater);
    connect(thread, &QThread::finished, this, [this, engine, thread]() {
        if (m_goose == engine)
            m_goose = nullptr;
        if (m_gooseThread == thread)
            m_gooseThread = nullptr;
        thread->deleteLater();
        updateActionButtons();
        updateStatsBar();
    });
    connect(engine, &GooseEngine::errorOccurred, this,
            [this](const PowerComm::Error &error) {
        appendEvent("GOOSE错误: " + error.message);
        QTimer::singleShot(0, this, [this]() { stopGoose(); });
    });
    connect(engine, &GooseEngine::published, this, [this](const QString &reference) {
        Q_UNUSED(reference);
        ++m_goosePublishedCount;
        if ((m_goosePublishedCount % 10U) == 0U)
            updateStatsBar();
    });
    connect(engine, &GooseEngine::pduReceived, this, [this](const GoosePdu &pdu) {
        ++m_gooseReceivedCount;
        const quint32 lastStateNumber = m_gooseLastStNum.value(pdu.gocbRef);
        if (pdu.stNum != lastStateNumber) {
            m_gooseLastStNum.insert(pdu.gocbRef, pdu.stNum);
            appendEvent(QString("GOOSE接收: %1 stNum=%2 sqNum=%3 数据集=%4 条目=%5")
                            .arg(pdu.gocbRef).arg(pdu.stNum).arg(pdu.sqNum)
                            .arg(pdu.datSet).arg(pdu.numDatSetEntries));
            updateStatsBar();
        } else if ((m_gooseReceivedCount % 10U) == 0U) {
            updateStatsBar();
        }
    });

    m_goose = engine;
    m_gooseThread = thread;
    m_goosePublishedCount = 0;
    m_gooseReceivedCount = 0;
    const auto channels = m_gooseChannels;
    const auto warnings = buildResult.warnings;
    connect(thread, &QThread::started, engine,
            [this, engine, netcard, effectiveSourceMac, channels, warnings]() {
        const PowerComm::Status status = engine->start(
            netcard, effectiveSourceMac, channels);
        QMetaObject::invokeMethod(this,
            [this, engine, status, netcard, channels, warnings]() {
            if (m_goose != engine)
                return;
            if (!status) {
                appendEvent("GOOSE: 启动失败 - " + status.error().message);
                stopGoose();
                return;
            }
            m_gooseRunning = true;
            int initializedPoints = 0;
            if (m_model) {
                for (int row = 0; row < m_model->pointCount(); ++row) {
                    const Simu61850Point &point = m_model->pointAt(row);
                    if (!isGoosePoint(point.reference))
                        continue;
                    QMetaObject::invokeMethod(engine, "onPointChanged", Qt::QueuedConnection,
                                              Q_ARG(QString, point.iedName),
                                              Q_ARG(QString, point.reference),
                                              Q_ARG(QVariant, point.currentValue),
                                              Q_ARG(quint8, point.quality));
                    ++initializedPoints;
                }
            }
            for (const PowerComm::Error &warning : warnings)
                appendEvent("GOOSE: " + warning.message);
            appendEvent(QString("GOOSE: 已启动，%1 个控制块，网卡 %2")
                            .arg(channels.size()).arg(netcard));
            appendEvent(QString("GOOSE: 已初始化 %1 个 DataSet 点").arg(initializedPoints));
            updateActionButtons();
            updateStatsBar();
        }, Qt::QueuedConnection);
    });
    thread->start();
}

void Simu61850Controller::stopGoose()
{
    m_gooseRunning = false;
    if (m_goose && m_gooseThread && m_gooseThread->isRunning()) {
        GooseEngine *engine = m_goose;
        QThread *thread = m_gooseThread;
        QMetaObject::invokeMethod(engine, [engine, thread]() {
            engine->stop();
            thread->quit();
        }, Qt::QueuedConnection);
        if (!thread->wait(5000)) {
            appendEvent("GOOSE: 停止超时，后台线程仍在清理");
            updateActionButtons();
            updateStatsBar();
            return;
        }
    }
    m_goose = nullptr;
    if (m_gooseThread)
        m_gooseThread->deleteLater();
    m_gooseThread = nullptr;
    m_goosePublishedCount = 0;
    m_gooseReceivedCount = 0;
    m_gooseChannels.clear();
    m_gooseLastStNum.clear();
    updateActionButtons();
}
