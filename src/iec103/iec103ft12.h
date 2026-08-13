#pragma once

#include <QObject>
#include <QByteArray>

// ====================================================================
// FT1.2 链路层解析（IEC 60870-5-103）
//
// 固定帧： 10 控制域 地址域 校验码 16        （共 5 字节）
// 可变帧： 68 长度 长度 68 控制域 地址域 ASDU 校验码 16
//          （长度=控制域+地址域+ASDU 的字节数，校验码=控制域+地址域+ASDU 的累加和）
//
// 本类为无状态 → 有状态转换的字节流解析器：逐字节喂入串口数据，
// 完整且校验通过的一帧解析成功信号发出；粘包/半包/噪声自动处理。
// 不依赖任何 Qt Widget，可在工作线程或测试中直接使用。
// ====================================================================

/// FT1.2 链路帧（解析结果）
struct Iec103Frame
{
    bool fixed = false;       ///< true=固定帧，false=可变帧
    quint8 control = 0;       ///< 控制域
    quint8 address = 0;       ///< 地址域（从站地址）
    QByteArray asdu;          ///< 可变帧的 ASDU 内容（固定帧为空）

    /// 帧是否携带 ASDU 应用数据（可变帧且功能码为数据相关）
    bool hasAsdu() const { return !fixed && !asdu.isEmpty(); }
};

/// FT1.2 链路层解析器
class Iec103Ft12Parser : public QObject
{
    Q_OBJECT
public:
    explicit Iec103Ft12Parser(QObject *parent = nullptr);

    /// 清空接收缓冲（链路复位时调用）
    void reset();

    /// 喂入一段串口原始字节流（内部自动处理粘包/半包/噪声重同步）
    void appendData(const QByteArray &data);

    /// 已缓冲但尚未成帧的字节数（调试用）
    int bufferedSize() const { return m_buffer.size(); }

    // ---- 静态构造/校验工具（供模拟器与主站发送侧使用）----
    /// 构造固定帧（10 C A CS 16）
    static QByteArray buildFixedFrame(quint8 control, quint8 address);
    /// 构造可变帧（68 L L 68 C A ASDU CS 16）
    static QByteArray buildVariableFrame(quint8 control, quint8 address,
                                         const QByteArray &asdu);
    /// 校验一帧的校验码与结束字符是否合法
    static bool frameValid(const Iec103Frame &frame);
    /// 固定帧校验码 = (C + A) mod 256
    static quint8 fixedChecksum(quint8 control, quint8 address);
    /// 可变帧校验码 = (C + A + sum(ASDU)) mod 256
    static quint8 variableChecksum(quint8 control, quint8 address,
                                   const QByteArray &asdu);

signals:
    /// 解析出一帧完整且校验通过的链路帧
    void frameReceived(const Iec103Frame &frame);
    /// 解析错误（校验失败/长度非法/起始符非法等）
    void parseError(const QString &message);

private:
    /// 从缓冲头部尝试解析出一帧；返回 >0 成功消费字节数，0 等待更多数据，
    /// <0 为整帧校验失败，调用方应丢弃 |返回值| 字节后继续重同步
    int tryParseOne(QByteArray &buffer);
    /// 报告一次整帧校验失败并触发 parseError（不修改缓冲）
    void failFrame(const QString &reason);
    /// 丢弃缓冲中第一个字节并报告错误（噪声重同步）
    void dropFirst(QByteArray &buffer, const QString &reason);

    QByteArray m_buffer;   ///< 串口接收缓冲（粘包/半包累积）
};
