#include "iec104worker.h"

#include <QTimer>

// ================= 构造 / 析构 =================
Iec104Worker::Iec104Worker(QObject *parent)
    : QObject(parent)
{
}

Iec104Worker::~Iec104Worker()
{
    // 连接资源在 shutdown() 中已释放；此处仅兜底清理轮询定时器
    stopPollTimer();
}

// ================= 连接管理 =================
void Iec104Worker::startConnection(const QString &host, int port, const QString &localIp)
{
    // 清理上一个连接（重连场景下可能是仍处于活动状态的旧连接）
    destroyConnection();

    m_con = CS104_Connection_create(host.toUtf8().constData(), port);
    if (m_con == nullptr) {
        emit connectFailed();
        return;
    }

    // 调小 TCP 连接超时（3s），避免目标不可达时自动重连被阻塞过久；
    // 其余 APCI 参数（k=12/w=8/t0=10/t1=15/t2=10/t3=20）保持库默认值。
    CS104_Connection_setConnectTimeout(m_con, 3000);

    // 绑定本机源地址（多网卡/A网隔离环境）：空 IP 时由系统自动选路。
    // 必须在 startThreadless 前设置；本地端口用 0（系统分配）。
    if (!localIp.isEmpty())
        CS104_Connection_setLocalAddress(m_con, localIp.toUtf8().constData(), 0);

    // 注册回调：连接事件 / ASDU 接收 / 原始帧（均在工作者线程回调）
    CS104_Connection_setConnectionHandler(m_con, &Iec104Worker::connectionHandler, this);
    CS104_Connection_setASDUReceivedHandler(m_con, &Iec104Worker::asduHandler, this);
    CS104_Connection_setRawMessageHandler(m_con, &Iec104Worker::rawMessageHandler, this);

    // 阻塞连接（最长 T0 秒），成功后进入 threadless 轮询；
    // 连接建立时库会同步触发 OPENED 事件，connectionHandler 随即自动发送 STARTDT
    if (CS104_Connection_startThreadless(m_con) == false) {
        CS104_Connection_destroy(m_con);
        m_con = nullptr;
        emit connectFailed();
        return;
    }

    startPollTimer();
}

void Iec104Worker::stopConnection()
{
    destroyConnection();
}

void Iec104Worker::shutdown()
{
    destroyConnection();
    emit shutdownFinished();
}

// ================= 发送 =================
void Iec104Worker::sendAsdu(const QByteArray &asduBytes)
{
    // 库未处于运行态（未连接/已断开）时直接丢弃，避免向失效连接写数据
    if (m_con == nullptr || CS104_Connection_isThreadless(m_con) == false)
        return;

    if (asduBytes.size() < 6)
        return;

    // 业务侧已构造完整 ASDU 字节（含 6 字节头），交由库完成 APCI 封帧与发送队列。
    // 注意：createFromBuffer 直接引用传入缓冲，故必须在 sendASDU 返回后再销毁。
    CS101_AppLayerParameters params = CS104_Connection_getAppLayerParameters(m_con);
    CS101_ASDU asdu = CS101_ASDU_createFromBuffer(params,
        reinterpret_cast<uint8_t *>(const_cast<char *>(asduBytes.constData())),
        asduBytes.size());
    if (asdu == nullptr)
        return;

    // sendASDU 在 k 发送窗口已满（对端长期未确认）或连接不可用时会静默丢弃并返回 false，
    // 这里把失败暴露到事件日志，避免“命令发出去了但装置没收到”无从排查
    if (CS104_Connection_sendASDU(m_con, asdu) == false)
        emit sendFailed();
    CS101_ASDU_destroy(asdu);
}

void Iec104Worker::sendTestFrame()
{
    if (m_con == nullptr || CS104_Connection_isThreadless(m_con) == false)
        return;

    // TESTFR_ACT U 帧（APDU）：0x68 04 43 00 00 00
    uint8_t frame[] = {0x68, 0x04, 0x43, 0x00, 0x00, 0x00};
    CS104_Connection_sendMessage(m_con, frame, 6);
}

void Iec104Worker::sendStartDT()
{
    if (m_con == nullptr || CS104_Connection_isThreadless(m_con) == false)
        return;

    CS104_Connection_sendStartDT(m_con);
}

void Iec104Worker::sendStopDT()
{
    if (m_con == nullptr || CS104_Connection_isThreadless(m_con) == false)
        return;

    CS104_Connection_sendStopDT(m_con);
}

// ================= lib60870 回调 =================
void Iec104Worker::connectionHandler(void *parameter, CS104_Connection connection,
                                     CS104_ConnectionEvent event)
{
    Q_UNUSED(connection);
    auto *self = static_cast<Iec104Worker *>(parameter);

    if (event == CS104_CONNECTION_OPENED) {
        // TCP 已建立：立即发送 STARTDT_ACT 完成应用层握手。
        // 注意此时 isThreadlessMode 尚未置位，直接使用回调传入的连接对象。
        CS104_Connection_sendStartDT(connection);
    } else if (event == CS104_CONNECTION_CLOSED) {
        if (self->m_suppressClosed) {
            // 主动关闭（stopConnection/重连替换/销毁）产生的 CLOSED 不转发，
            // 避免客户端误判为异常断开而触发自动重连
            self->m_suppressClosed = false;
            return;
        }
    }

    emit self->connectionEvent(static_cast<int>(event));
}

bool Iec104Worker::asduHandler(void *parameter, int address, CS101_ASDU asdu)
{
    Q_UNUSED(address);
    auto *self = static_cast<Iec104Worker *>(parameter);

    // 把库内 ASDU 重建为完整 ASDU 字节（TI+VSQ+COT(2)+CA(2)+信息体），
    // 供客户端按既有字节解析逻辑处理（含 COT 的 P/N、测试位还原）
    QByteArray bytes;
    bytes.append(static_cast<char>(CS101_ASDU_getTypeID(asdu)));
    bytes.append(static_cast<char>(CS101_ASDU_getVSQ(asdu)));

    quint8 cot = static_cast<quint8>(CS101_ASDU_getCOT(asdu)) & 0x3f;
    if (CS101_ASDU_isNegative(asdu))
        cot |= 0x40;   // P/N 位：否定确认
    if (CS101_ASDU_isTest(asdu))
        cot |= 0x80;   // 测试位
    bytes.append(static_cast<char>(cot));

    bytes.append(static_cast<char>(static_cast<quint8>(CS101_ASDU_getOA(asdu))));

    const int ca = CS101_ASDU_getCA(asdu);
    bytes.append(static_cast<char>(ca & 0xFF));
    bytes.append(static_cast<char>((ca >> 8) & 0xFF));

    bytes.append(reinterpret_cast<const char *>(CS101_ASDU_getPayload(asdu)),
                 CS101_ASDU_getPayloadSize(asdu));

    emit self->asduReceived(bytes);
    return true;
}

void Iec104Worker::rawMessageHandler(void *parameter, uint8_t *msg, int msgSize, bool sent)
{
    auto *self = static_cast<Iec104Worker *>(parameter);
    const QByteArray frame(reinterpret_cast<const char *>(msg), msgSize);

    if (sent) {
        emit self->frameSent(frame);
    } else {
        // TESTFR_CON（U 帧 0x83）由库内部消费，业务层无回调，这里主动识别并转发，
        // 使界面“发送测试帧”按钮能获得可见回复
        if (msgSize == 6 && msg[0] == 0x68 && msg[2] == 0x83)
            emit self->testFrameConfirmed();
        emit self->frameReceived(frame);
    }
}

// ================= 内部 =================
void Iec104Worker::destroyConnection()
{
    stopPollTimer();

    if (m_con == nullptr)
        return;

    // 主动停止：抑制 stopThreadless 同步触发的 CLOSED 事件
    m_suppressClosed = true;
    if (CS104_Connection_isThreadless(m_con))
        CS104_Connection_stopThreadless(m_con);
    m_suppressClosed = false;   // 兜底复位（未触发 CLOSED 的情形）

    CS104_Connection_destroy(m_con);
    m_con = nullptr;
}

void Iec104Worker::startPollTimer()
{
    stopPollTimer();

    // 定时器在工作者线程创建（startConnection 在工作者线程执行），归属正确
    m_pollTimer = new QTimer(this);
    m_pollTimer->setInterval(20);
    connect(m_pollTimer, &QTimer::timeout, this, [this]() {
        // run() 返回 false：连接已关闭/失败（库内部已 stopThreadless 并触发 CLOSED）
        if (m_con == nullptr || CS104_Connection_run(m_con, 5) == false)
            m_pollTimer->stop();
    });
    m_pollTimer->start();
}

void Iec104Worker::stopPollTimer()
{
    if (m_pollTimer) {
        m_pollTimer->stop();
        delete m_pollTimer;
        m_pollTimer = nullptr;
    }
}
