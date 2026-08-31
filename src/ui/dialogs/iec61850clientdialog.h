#pragma once

#include <QDialog>
#include <QDateTime>
#include <QMap>
#include <QStringList>
#include <memory>

#include "include/communicationfacades.h"

namespace Ui { class Iec61850ClientDialog; }

/// 61850 客户端应用界面（独立版 MMS 客户端）
///
/// 连接 MMS 服务端（如独立 61850 服务端/装置模拟），提供域与变量浏览、
/// 读取选中/读取全部、写入布尔/浮点/整数（遥控/遥调）、InformationReport
/// 数据更新展示与点表值回填、通信事件与报文日志。
/// 可选加载与服务端一致的 SCD 文件，为变量表补充 IED 名称与点描述。
class Iec61850ClientDialog : public QDialog
{
    Q_OBJECT
public:
    explicit Iec61850ClientDialog(QWidget *parent = nullptr);
    ~Iec61850ClientDialog() override;

    /// 注入 SCD 模型映射（选择 SCD 文件后由界面调用；公开以便单元测试）：
    /// domainToIed：域名（IED+LD）→ IED 名；refToDesc：完整引用 → 描述；
    /// doiToDesc："完整域/LN.DO" → DOI 级描述（兜底，不接受剥 IED 的键）
    void applyScdModel(const QMap<QString, QString> &domainToIed,
                       const QMap<QString, QString> &refToDesc,
                       const QMap<QString, QString> &doiToDesc);

private slots:
    void onConnect();
    void onDisconnect();
    void onChooseScd();
    void onListDomains();
    void onListVars();
    void onReadSelected();
    void onReadAll();
    void onWriteSelected();
    void onFilterChanged();
    void onRowDoubleClicked(int row, int column);
    void onClientStateChanged(Iec61850Client::State state);
    void onClientEvent(const QString &event);
    void onNameListReceived(const QString &domain, const QStringList &names,
                            const PowerComm::Error &error);
    void onValueRead(const QString &domain, const QString &item,
                     const QVariant &value, const PowerComm::Error &error);
    void onWriteFinished(const QString &domain, const QString &item,
                         const PowerComm::Error &error);
    void onReportReceived(const QString &dataset,
                          const QVector<Iec61850ReportItem> &items);
    void onDomainChanged(const QString &domain);

private:
    /// 变量表行数据（按变量名解析出的展示信息 + 运行态）
    struct VarRow {
        QString name;           ///< 变量名（域内，如 GGIO1$ST$Alm1）
        QString ln;             ///< 逻辑节点（GGIO1）
        QString fc;             ///< 功能约束（ST/MX/CO/SP...）
        QString typeText;       ///< 点类型文本（遥信/遥测/遥控/遥调/其他）
        QString desc;           ///< 描述（SCD 匹配，可为空）
        QVariant value;         ///< 最近读取/报告值
        QDateTime updateTime;   ///< 值更新时间
        bool hasValue = false;  ///< 是否已获得过值
    };

    void appendEvent(const QString &event);
    void appendReport(const QString &line);
    void refreshTable();
    /// 单行刷新（值/时间列），用于报告回填与单点读取后的局部更新
    void updateRowCells(int row, const VarRow &row_);
    /// 解析变量名为 LN/FC/类型并匹配描述，构建 VarRow
    VarRow makeVarRow(const QString &name) const;
    /// 按域名+变量名查描述：精确引用 → DOI 兜底
    QString descFor(const QString &domain, const QString &name) const;
    /// 域名 → IED 名（未加载 SCD 时返回域名本身）
    QString iedFor(const QString &domain) const;
    /// 按过滤条件（类型/关键字）判断行是否可见
    bool rowVisible(const VarRow &row_) const;
    QString selectedVariable() const;
    void setOperationPending(bool pending);
    void clearReadQueue();
    /// 取队列中下一个变量发起读取；队列空或未受理返回 false
    bool readNextQueued();

    std::unique_ptr<Ui::Iec61850ClientDialog> ui;
    Iec61850Client m_client;
    QMap<QString, VarRow> m_rows;       ///< 变量名 → 行数据（当前域）
    QMap<QString, int> m_rowByName;     ///< 变量名 → 可见表格行号（refreshTable 重建）
    QString m_variableDomain;           ///< 当前变量表所属域
    bool m_operationPending = false;
    QStringList m_readQueue;            ///< 读取全部队列（逐个在途请求）
    int m_reportCount = 0;              ///< 已接收报告条数

    // SCD 模型映射（可选；未加载时 IED/描述列显示占位符）
    QMap<QString, QString> m_domainToIed;
    QMap<QString, QString> m_refToDesc;
    QMap<QString, QString> m_doiToDesc;
};
