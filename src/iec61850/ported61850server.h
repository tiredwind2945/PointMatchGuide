#pragma once

#include <QObject>
#include <QMap>
#include <QString>
#include <QThread>
#include <QMutex>
#include "p61850server.h"

class Simu61850Model;
class P6Data;

/// IEC 61850 MMS Server（基于公司通用 61850 模拟器 simu61850 移植内核）
///
/// 内部承载 P61850Server（P6 数据模型 + RCB 报告 + 遥控状态机）与
/// SISCO MMSLite 协议栈，对外提供与旧手写服务器一致的 API：
///   启动/停止、点表模型绑定、按引用设值、MMS Write/遥控落地信号。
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

    /// 绑定点表模型（值变化时驱动 P6 模型并触发 RCB 报告；启动前调用）
    void setPointModel(Simu61850Model *model);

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

    /// 状态查询
    ServerState state() const;
    bool isRunning() const { return state() == Running; }
    int clientCount() const;
    quint32 reportCount() const;
    /// 按本工程 reference 查找 P6 数据节点（支持遥测 stVal→mag.f 别名），
    /// 找不到返回 nullptr；公开以便测试与外部校验复用。
    P6Data *findP6Data(const QString &ref) const;

signals:
    void stateChanged(Ported61850Server::ServerState state);
    void clientConnected(const QString &ip);
    void clientDisconnected(const QString &ip);
    void eventOccurred(const QString &event);
    void errorOccurred(const QString &errorString);
    /// 数据变化已下发到 P6 模型（含 Report 触发）
    void reportSent(const QString &ied, const QString &ref);
    /// 远动 MMS Write / 遥控落地（供对点引擎下行验证）
    void mmsWriteReceived(const QString &ref, const QVariant &value);

public slots:
    /// 点表数据变化 → 同步 P6 模型并触发 RCB 报告（自动投递到工作线程执行）
    void onDataChanged(const QString &ied, const QString &ref,
                       const QVariant &value, quint8 quality);

private slots:
    /// 工作线程内执行：SCD 加载 → 特权端口 → 启动 MMSLite 栈
    void doStartServer(const QString &ip, int port);
    /// 工作线程内执行：停止协议栈事件线程
    void doStopServer();

protected:
    // ---- P61850Server / MMSServer 虚函数覆写（协议栈回调）----

    /// 客户端关联：按远端 IP 选择 IED；未匹配时回退第一个 IED
    void *BindServer(quint32 remoteip, quint32 localip) override;

    /// 普通 MMS Write 落地：更新点表并转发给对点引擎
    int WriteValue(MMSData *data, bool &update, const QVariant &value) override;

    /// 遥控 Select / Operate / Cancel（SBO 状态机回调）
    void ControlSelect(MMSData *data, const QVariant &v) override;
    void ControlOper(MMSData *data, const QVariant &v) override;
    void ControlCancel(MMSData *data, const QVariant &v) override;

private:
    /// 遍历 P6 模型建立 引用 → P6Data 索引（剥 IED 前缀后的 LD/... 形式）
    void buildRefMap();

    /// 按 MMS 对象（P6Data）反查本工程 reference；找不到返回空串
    QString refOfP6Data(MMSData *data) const;

    /// 把值写入点表行（MMS Write/遥控落地），成功返回行号，失败返回 -1
    int applyValueToModel(const QString &ref, const QVariant &value);

    void setState(ServerState s);
    /// 写运行时配置（<appDir>/../etc/p61850.ini），失败返回 false
    bool writeIni(const QString &ip, int port, QString *errMsg);

    Simu61850Model *m_pointModel = nullptr;   // 点表模型（本工程数据源）
    QString m_scdFile;                        // SCD 文件路径
    QMap<QString, QString> m_iedByIp;         // IP → IED 名称
    QMap<QString, P6Data *> m_refMap;         // LD/LN$FC$DO$DA → P6Data
    QStringList m_iedNames;                   // 已加载 IED 名称（供 const 查找使用）
    QThread m_worker;                         // 工作线程（SCD 加载/协议栈/MMS 事件）
    mutable QMutex m_stateMutex;              // 保护 m_state / m_reportCount
    ServerState m_state = Stopped;
    quint32 m_reportCount = 0;
    QString m_defaultIed;                     // 未匹配 IP 时回退的 IED 名
};
