#pragma once

#include <QObject>
#include <QMap>
#include <QString>
#include <QStringList>
#include <QThread>
#include <QMutex>
#include <QAtomicInt>
#include <QDateTime>
#include "p61850server.h"

class P6Data;

/// IEC 61850 MMS Server（基于公司通用 61850 模拟器 simu61850 移植内核）
///
/// 内部承载 P61850Server（P6 数据模型 + RCB 报告 + 遥控状态机）与
/// SISCO MMSLite 协议栈，对外提供与旧手写服务器一致的 API：
///   启动/停止、按引用设值、MMS Write/遥控落地信号。
///
/// 线程模型：
///   P61850Server 实例本身运行在调用方线程（UI 线程）；
///   SCD 加载、MMSLite 协议栈、MMS 事件回调在 m_worker 工作线程执行。
///   协议栈回调（WriteValue/ControlOper 等）不得直接读写 UI 线程的数据，
///   统一通过 mmsWriteRequested 信号投递到主线程，由控制器落地点表后再回写 P6 模型。
///
/// 引用格式适配：
///   本工程点表 reference = "<IED><LD>/<LN>$<FC>$<DO>$<DA>"；
///   P6 模型内部引用 = "<LD>/<LN>$<FC>$<DO>$<DA>"（不含 IED 前缀）。
///   查找时先剥掉 IED 名前缀再匹配，保证两套数据源可互查。
class Ported61850Server : public P61850Server
{
    Q_OBJECT
public:
    enum ServerState { Stopped, Starting, Running };
    Q_ENUM(ServerState)

    explicit Ported61850Server(QObject *parent = nullptr);
    ~Ported61850Server() override;

    /// 设置启动时加载 SCD 的 IED 过滤列表（仅加载这些 IED 的数据模型；
    /// 为空则加载全部；启动前调用）
    void setIedFilter(const QStringList &filter);

    /// 设置 SCD 文件路径（启动时加载到 P6 模型；为空则跳过；启动前调用）
    void setScdFile(const QString &path);

    /// 设置 IP → IED 名称映射（按连接远端 IP 选择 IED 数据模型；启动前调用）
    void setIedByIpMap(const QMap<QString, QString> &map);

    /// 启动 61850 服务（异步）：写配置 → 工作线程加载 SCD → 启动 MMSLite 栈。
    /// 返回 true 表示已受理（最终结果通过 stateChanged/errorOccurred 信号通知）；
    /// 返回 false 表示参数/配置立即校验失败（errMsg 给出原因）。
    bool startServer(const QString &ip, int port, QString *errMsg = nullptr);

    /// 停止服务（异步，在工作线程执行）
    void stopServer();

    /// 程序退出专用：在协议线程串行拆栈、迁回对象并等待工作线程结束。
    /// 返回 false 表示在 timeoutMs 内未完成，此时调用方不得销毁本对象。
    bool shutdownAndWait(int timeoutMs = 10000);

    /// 状态查询
    ServerState state() const;
    bool isRunning() const { return state() == Running; }
    int clientCount() const;
    quint32 reportCount() const;
    /// 按本工程 reference 查找 P6 数据节点（支持遥测 stVal→mag.f 别名），
    /// 找不到返回 nullptr；公开以便测试与外部校验复用。
    P6Data *findP6Data(const QString &ref) const;
    /// 跨线程安全检查 Reference 能否落到当前已加载的 P6 协议模型。
    bool hasP6Data(const QString &ref) const;

    /// P6 模型 DO 级描述表（引用 → 中文描述，启动加载 SCD 后在 worker 线程构建，
    /// 之后只读）：供点表名称列显示与客户端一致的描述，不依赖重新导入
    QMap<QString, QString> doDescs() const { return m_doDescs; }

signals:
    void stateChanged(Ported61850Server::ServerState state);
    void clientConnected(const QString &ip, const QString &iedName);
    void clientDisconnected(const QString &ip, const QString &iedName);
    void eventOccurred(const QString &event);
    void errorOccurred(const QString &errorString);
    /// RFC1006 层完整 TPKT 原始帧，用于界面报文日志展示。
    void frameSent(const QByteArray &raw);
    void frameReceived(const QByteArray &raw);
    /// 数据变化已下发到 P6 模型（含 Report 触发）
    void reportSent(const QString &ied, const QString &ref);
    /// MMS 工作线程请求在主线程落地点表模型（远动 MMS Write/遥控落地）。
    /// 收到方必须在主线程调用 findP6Data/onDataChanged 回写 P6 模型。
    void mmsWriteRequested(const QString &p6Ref, const QVariant &value);

public slots:
    /// 点表数据变化 → 同步 P6 模型并触发 RCB 报告（自动投递到工作线程执行）
    bool onDataChanged(const QString &ied, const QString &ref,
                       const QVariant &value, quint8 quality,
                       const QDateTime &timestamp = {});

private slots:
    /// 工作线程内执行：SCD 加载 → 特权端口 → 启动 MMSLite 栈
    void doStartServer(const QString &ip, int port);
    /// 工作线程内执行：停止协议栈事件线程
    void doStopServer();

protected:
    // ---- P61850Server / MMSServer 虚函数覆写（协议栈回调）----

    /// 客户端关联：按远端 IP 选择 IED；未匹配时回退第一个 IED
    void *BindServer(quint32 remoteip, quint32 localip) override;

    /// 普通 MMS Write 落地：投递到主线程落地点表（mmsWriteRequested）
    int WriteValue(MMSData *data, bool &update, const QVariant &value) override;

    /// 遥控 Select / Operate / Cancel（SBO 状态机回调）
    void ControlSelect(MMSData *data, const QVariant &v) override;
    void ControlOper(MMSData *data, const QVariant &v) override;
    void ControlCancel(MMSData *data, const QVariant &v) override;

private:
    /// 遍历 P6 模型建立 引用 → P6Data 索引（剥 IED 前缀后的 LD/... 形式）
    void buildRefMap();
    /// 收集 P6 模型 DO 级节点的中文描述（worker 线程，LoadSCD 后调用）
    void collectDoDescs();

    void setState(ServerState s);
    /// 写运行时配置（<appDir>/../etc/p61850.ini），失败返回 false
    bool writeIni(const QString &ip, int port, QString *errMsg);

    QString m_scdFile;                        // SCD 文件路径
    QMap<QString, QString> m_iedByIp;         // IP → IED 名称
    QMap<QString, QString> m_doDescs;         // DO 级引用 → 中文描述（启动后只读）
    QMap<QString, P6Data *> m_refMap;         // LD/LN$FC$DO$DA → P6Data
    QStringList m_iedNames;                   // 已加载 IED 名称（供 const 查找使用）
    QStringList m_iedFilter;                  // 启动时加载 SCD 的 IED 过滤列表
    QThread m_worker;                         // 工作线程（SCD 加载/协议栈/MMS 事件）
    mutable QMutex m_stateMutex;              // 保护 m_state / m_reportCount
    ServerState m_state = Stopped;
    quint32 m_reportCount = 0;
    QString m_defaultIed;                     // 未匹配 IP 时回退的 IED 名
    QMap<QString, QStringList> m_clientIedMap; // 连接IP → 各 association 的IED（协议栈线程独占）
    QAtomicInt m_stopPending = 0;             // 停止已受理但工作线程尚未执行完
};
