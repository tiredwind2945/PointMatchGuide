// IEC 104 GI smoke test against a real 104 server (console, no GUI).
// Usage: pmg_104_gi_test [ip] [port] [asdu] [waitMs]
//   Defaults: 172.18.87.60 2404 1 10000
// Flow: connect -> STARTDT handshake -> send general interrogation ->
//       collect yx/yc + diagnostic events -> print statistics.
// Purpose: verify the "GI cannot fetch any data" issue on the master-sim page
//          by connecting directly to the real server - distinguishes parser
//          problems (frames arrive but page shows nothing) from server
//          behaviour (immediate ACT_TERM without data / ASDU addr mismatch /
//          unsupported type IDs).
#include <QtCore/QCoreApplication>
#include <QtCore/QElapsedTimer>
#include <QtCore/QDateTime>
#include <QtCore/QStringList>
#include <QtCore/QMap>

#include "integration/powercomm/communicationfacades.h"

#include <cmath>
#include <cstdio>

// Spin the GUI-thread event loop (the client worker thread runs its own loop)
static void spin(int ms)
{
    QElapsedTimer t;
    t.start();
    while (t.elapsed() < ms)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);

    const QString ip     = argc > 1 ? QString::fromLocal8Bit(argv[1])
                                    : QStringLiteral("172.18.87.60");
    const int port       = argc > 2 ? QString::fromLocal8Bit(argv[2]).toInt() : 2404;
    const int asdu       = argc > 3 ? QString::fromLocal8Bit(argv[3]).toInt() : 1;
    const int waitMs     = argc > 4 ? QString::fromLocal8Bit(argv[4]).toInt() : 10000;

    std::printf("== 104 GI smoke test: %s:%d  asdu=%d  wait %d ms ==\n\n",
                qPrintable(ip), port, asdu, waitMs);

    Iec104Client client;
    client.setAsduAddr(static_cast<quint16>(asdu));

    int yxCount = 0, ycCount = 0;
    QStringList events;
    QStringList yxSample, ycSample;
    bool giComplete = false;
    quint32 yxMin = 0xFFFFFFFF, yxMax = 0, ycMin = 0xFFFFFFFF, ycMax = 0;
    int ycNonZero = 0;
    QMap<int, int> tiCount;
    QStringList rxHex;   // 原始 I 帧 hex（含 APCI），供人工核对字节布局

    // TI distribution from raw I-frames (ASDU[0] = TI)
    QObject::connect(&client, &Iec104Client::frameReceived,
                     [&](const QByteArray &raw) {
        if (raw.size() >= 10 && static_cast<quint8>(raw.at(0)) == 0x68
            && (static_cast<quint8>(raw.at(2)) & 0x01) == 0) {
            tiCount[static_cast<quint8>(raw.at(6))]++;
            if (rxHex.size() < 30)
                rxHex << raw.toHex(' ').toUpper();
        }
    });

    QObject::connect(&client, &Iec104Client::yxDataReceived,
                     [&](quint32 ioa, bool v, quint8 q, const QDateTime &ts) {
        ++yxCount;
        yxMin = qMin(yxMin, ioa);
        yxMax = qMax(yxMax, ioa);
        if (yxSample.size() < 15)
            yxSample << QString("IOA=%1 val=%2 q=0x%3 ts=%4")
                        .arg(ioa).arg(v ? "ON" : "OFF")
                        .arg(q, 2, 16, QLatin1Char('0'))
                        .arg(ts.isValid() ? ts.toString("HH:mm:ss.zzz") : "-");
    });
    QObject::connect(&client, &Iec104Client::ycDataReceived,
                     [&](quint32 ioa, float v, quint8 q, const QDateTime &ts) {
        ++ycCount;
        ycMin = qMin(ycMin, ioa);
        ycMax = qMax(ycMax, ioa);
        if (std::fabs(v) > 1e-6f)
            ++ycNonZero;
        if (ycSample.size() < 15)
            ycSample << QString("IOA=%1 val=%2 q=0x%3 ts=%4")
                        .arg(ioa).arg(v, 0, 'f', 3)
                        .arg(q, 2, 16, QLatin1Char('0'))
                        .arg(ts.isValid() ? ts.toString("HH:mm:ss.zzz") : "-");
    });
    QObject::connect(&client, &Iec104Client::eventOccurred,
                     [&](const QString &e) { events.append(e); });
    QObject::connect(&client, &Iec104Client::generalInterrogationComplete, [&]() {
        giComplete = true;
    });

    // ===== connect =====
    client.connectTo(ip, port);
    QElapsedTimer wait;
    wait.start();
    while (!client.isConnected() && wait.elapsed() < 5000)
        spin(20);
    if (!client.isConnected()) {
        std::printf("FAIL: connect %s:%d failed (not Connected within 5s)\n",
                    qPrintable(ip), port);
        for (const QString &e : events)
            std::printf("  [event] %s\n", qPrintable(e));
        return 1;
    }
    std::printf("OK: connected (STARTDT confirmed), sending GI...\n\n");

    // ===== general interrogation =====
    client.sendGeneralInterrogation();

    QElapsedTimer giWait;
    giWait.start();
    while (giWait.elapsed() < waitMs) {
        spin(100);
        if (giComplete) {
            spin(1000);   // drain trailing data after ACT_TERM / timeout
            break;
        }
        if (client.state() != Iec104Client::Connected) {
            std::printf("WARN: connection state changed to %d during wait\n",
                        int(client.state()));
            break;
        }
    }

    // ===== result =====
    std::printf("== result ==\n");
    std::printf("state: %s  online %lld s  TX=%u  RX=%u\n",
                client.state() == Iec104Client::Connected ? "Connected" : "Disconnected",
                client.onlineSeconds(), client.txCount(), client.rxCount());
    if (yxCount > 0)
        std::printf("yx: %d (IOA %u ~ %u)\n", yxCount, yxMin, yxMax);
    else
        std::printf("yx: 0\n");
    std::printf("yc: %d (IOA %u ~ %u, nonzero %d)\n", ycCount, ycMin, ycMax, ycNonZero);
    std::printf("GI complete: %s\n",
                giComplete ? "yes (ACT_TERM or 30s timeout)" : "no (wait window elapsed)");

    if (!tiCount.isEmpty()) {
        std::printf("\n-- received I-frame TI distribution --\n");
        for (auto it = tiCount.constBegin(); it != tiCount.constEnd(); ++it)
            std::printf("  TI=%d : %d frames\n", it.key(), it.value());
    }

    if (!rxHex.isEmpty()) {
        std::printf("\n-- raw I-frames (hex, first %d) --\n", rxHex.size());
        for (const QString &s : rxHex)
            std::printf("  %s\n", qPrintable(s));
    }

    if (yxSample.isEmpty() && ycSample.isEmpty()) {
        std::printf("\n** no data received **\n");
    } else {
        if (!yxSample.isEmpty()) {
            std::printf("\n-- yx sample (first %d) --\n", yxSample.size());
            for (const QString &s : yxSample)
                std::printf("  %s\n", qPrintable(s));
        }
        if (!ycSample.isEmpty()) {
            std::printf("\n-- yc sample (first %d) --\n", ycSample.size());
            for (const QString &s : ycSample)
                std::printf("  %s\n", qPrintable(s));
        }
    }

    std::printf("\n-- event log (%d) --\n", events.size());
    for (const QString &e : events)
        std::printf("  %s\n", qPrintable(e));

    client.disconnect();
    spin(200);

    const bool ok = (yxCount + ycCount) > 0;
    std::printf("\n%s\n", ok ? "GI TEST: PASS (data received)" : "GI TEST: FAIL (no data)");
    return ok ? 0 : 1;
}
