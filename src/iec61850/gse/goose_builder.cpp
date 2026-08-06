#include "goose_builder.h"

namespace {

// 用十六进制序号生成默认 APPID（0001, 0002, ...）
QString defaultAppId(int index)
{
    return QString("%1").arg(index + 1, 4, 16, QLatin1Char('0')).toUpper();
}

// 用十六进制序号生成默认组播 MAC（01-0C-CD-01-00-xx）
QString defaultMulticastMac(int index)
{
    return QString("01-0C-CD-01-00-%1").arg(index + 1, 2, 16, QLatin1Char('0')).toUpper();
}

} // namespace

QVector<GooseChannel> buildGooseChannels(const QVector<GseControl> &gcb,
                                         const CommunicationInfo &comm,
                                         QString *errMsg)
{
    QVector<GooseChannel> channels;

    // 建立 (iedName, ldInst, cbName) → GSEInfo 索引
    QMap<QString, const GseInfo *> gseIndex;
    for (const SubNetworkInfo &sub : comm.subnetworks) {
        for (const ConnectedAPInfo &cap : sub.connectedAPs) {
            for (const GseInfo &gse : cap.gses) {
                const QString key = cap.iedName + "/" + gse.ldInst + "/" + gse.cbName;
                gseIndex.insert(key, &gse);
            }
        }
    }

    int fallbackCount = 0;
    for (const GseControl &gc : gcb) {
        GooseChannel ch;
        ch.iedName = gc.iedName;
        ch.ldInst = gc.ldInst;
        ch.cbName = gc.cbName;
        ch.datSet = gc.datSet;
        ch.confRev = gc.confRev;
        ch.refs = gc.refs;
        ch.gocbRef = gc.iedName + "/" + gc.ldInst + "/LLN0$GO$" + gc.cbName;
        ch.goID = gc.appID.isEmpty() ? ch.gocbRef : gc.appID;

        const QString key = gc.iedName + "/" + gc.ldInst + "/" + gc.cbName;
        const GseInfo *gse = gseIndex.value(key, nullptr);
        if (gse) {
            ch.multicastMac = gse->mac;
            ch.appId = gse->appId;
            ch.vlanId = gse->vlanId;
            ch.vlanPriority = gse->vlanPriority;
            ch.minTime = gse->minTime;
            ch.maxTime = gse->maxTime;
        }

        // 缺少通信配置时回退默认组播 MAC / APPID
        if (ch.multicastMac.isEmpty()) {
            ch.multicastMac = defaultMulticastMac(channels.size());
            ++fallbackCount;
        }
        if (ch.appId.isEmpty())
            ch.appId = defaultAppId(channels.size());

        channels.append(ch);
    }

    if (errMsg && fallbackCount > 0) {
        *errMsg = QStringLiteral("%1 个 GOOSE 控制块缺少 Communication/GSE 通信配置，已使用默认组播 MAC 与 APPID。")
                      .arg(fallbackCount);
    }
    return channels;
}
