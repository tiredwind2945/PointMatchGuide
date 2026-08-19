#pragma once

#include <QObject>
#include <QTcpSocket>
#include <QByteArray>
#include <QStringList>
#include <QVariant>
#include <QTimer>

/// IEC 61850 MMS 客户端（轻量实现，手写 BER/OSI 关联，对齐 MMSLite 协议栈）
///
/// 能力：
///   - 连接/关联（TCP+COTP+COSP+COPP+ACSE AARQ+MMS Initiate）
///   - GetNameList（VMD 域列表；域内变量自动翻页）
///   - Read（解码布尔/整数/无符号/浮点/可见字符串）
///   - Write（布尔/浮点/整数，用于遥控/遥调）
///   - InformationReport 探测（仅事件提示，不解码数据）
/// 事件驱动：同一时刻仅一个在途请求，响应按状态分发，结果经信号返回。
/// 不依赖 Qt Widget，可在 GUI 线程或测试线程使用。
class Iec61850Client : public QObject
{
    Q_OBJECT
public:
    enum State { Disconnected, Connecting, Associated };
    Q_ENUM(State)

    explicit Iec61850Client(QObject *parent = nullptr);

    void connectTo(const QString &ip, int port);
    void disconnect();

    State state() const { return m_state; }
    bool isAssociated() const { return m_state == Associated; }

    /// 获取 VMD 域列表（domain 为空）或指定域内的变量列表（自动翻页，结果一次返回）
    bool requestNameList(const QString &domain = QString());
    /// 读取单个变量（结果经 valueRead 返回）
    bool readVariable(const QString &domain, const QString &item);
    /// 写入单个变量（支持 bool/float/double/int），结果经 writeFinished 返回
    bool writeVariable(const QString &domain, const QString &item, const QVariant &value);

signals:
    void stateChanged(Iec61850Client::State state);
    void eventOccurred(const QString &event);
    void nameListReceived(const QString &domain, const QStringList &names, bool complete);
    void valueRead(const QString &domain, const QString &item, bool ok,
                   const QVariant &value, const QString &error);
    void writeFinished(const QString &domain, const QString &item, bool ok,
                       const QString &error);
    /// 完整 TPKT 原始帧，用于界面报文日志展示。
    void frameSent(const QByteArray &raw);
    void frameReceived(const QByteArray &raw);
    /// 收到 InformationReport（未解码，附原始载荷）
    void reportReceived(const QByteArray &payload);

private slots:
    void onSocketConnected();
    void onReadyRead();
    void onSocketDisconnected();
    void onSocketError(QAbstractSocket::SocketError error);

private:
    enum class PendingOperation { None, NameList, Read, Write };

    // ---- BER / 报文构造（对齐 61850 冒烟测试验证过的编码）----
    static QByteArray berLen(int len);
    static QByteArray tlv(quint8 tag, const QByteArray &content);
    static QByteArray cospLen(int len);
    static QByteArray tpktData(const QByteArray &payload);
    static QByteArray buildSessionData(const QByteArray &coppData);
    static QByteArray buildCoppData(const QByteArray &mmsPdu);
    static QByteArray buildCp(const QByteArray &aarq);
    static QByteArray buildSessionConnect(const QByteArray &cp);
    static QByteArray buildAarq();
    static QByteArray buildGetNameList(int invokeId,
                                       const QByteArray &afterName = QByteArray());
    static QByteArray buildGetNameListDom(const QByteArray &domain, int invokeId,
                                          const QByteArray &afterName = QByteArray());
    static QByteArray buildRead(const QByteArray &domain, const QByteArray &item,
                                int invokeId);
    static QByteArray buildWrite(const QByteArray &domain, const QByteArray &item,
                                 const QByteArray &data, int invokeId);
    static QByteArray buildBoolData(bool v);
    static QByteArray buildFloatData(float v);
    static QByteArray buildIntData(qint32 v);
    static QStringList extractNames(const QByteArray &payload);
    /// 剥离 COSP GIVE-TOKEN 与 COPP 包装，返回 MMS PDU（失败返回空）
    static QByteArray unwrapMmsPdu(const QByteArray &payload);
    /// 解析 MMS Data 元素（布尔/整数/无符号/浮点/可见字符串），其它类型返回 false
    static bool decodeData(const QByteArray &dataTlv, QVariant *out);

    void sendMms(const QByteArray &mmsPdu);
    void sendFrame(const QByteArray &raw);
    void processPayload(const QByteArray &payload);
    void processAssociatedPayload(const QByteArray &payload);
    void failPending(const QString &error);
    void setState(State s);
    int nextInvokeId() { return m_invokeId++; }

    QTcpSocket m_sock;
    State m_state = Disconnected;
    QByteArray m_rx;

    // 关联状态机
    bool m_associated = false;

    // 在途请求
    bool m_requestPending = false;
    PendingOperation m_pendingOperation = PendingOperation::None;
    QString m_pendingDomain;
    QString m_pendingItem;
    int m_pendingInvoke = 0;
    QTimer m_requestTimer;           ///< 请求超时（默认 10s），超时按失败处理
    // GetNameList 翻页
    QString m_gnlDomain;
    QStringList m_gnlNames;
    int m_invokeId = 1;
};
