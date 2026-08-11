#pragma once

/******************************************************************************
 * EXCEL 文件解析器
 * 负责解析 EXCEL 文件，提取遥信、遥测信息
 * 支持多种格式的主站点表：
 *   - 简洁型（3列：点号/间隔/信号）
 *   - 详细型（多列：序号/回路/信号名/装置/分类等）
 * *****************************************************************************/

#include <QString>
#include <QList>
#include <QStringList>
#include <QVariantMap>
#include <functional>

class QTableWidget;
namespace QXlsx { class Document; }

/// 基础点信息（向后兼容）
struct XlsxPoint
{
    int id = 0;             // 点号
    QString name;           // 间隔名称
    QString desc;           // 信号描述
};

/// 扩展点信息（灵活解析结果）
struct XlsxPointEx
{
    int id = 0;             // 点号
    QString bayName;        // 间隔/回路名称
    QString signalName;     // 信号描述
    QString device;         // 采样装置名称（可选）
    QString category;       // 信号分类（可选）
    double ratio = 1.0;     // 二次变比（如 "800/5" → 160.0），仅遥测表有
    int startIoa = 0;       // 本表 104 通道起始位置（如遥控表 "6002"→0x6002），
                            // 仅遥控/遥调表解析时填充；未识别为 0
};

class XlsxParser
{
public:
    XlsxParser();
    ~XlsxParser();

    static bool isValidFile(const QString &filePath, const QString &sheetName);

    // ---- 保留：按固定模板解析（向后兼容） ----
    QList<XlsxPoint> parseSheet(const QString &filePath, const QString &sheetName,
                                int headerRow = 1);

    static void exportDataTable(const QString &filePath, QTableWidget *table);

    /// 导出一致性校验报告（数据表 + 统计汇总页）
    /// @param stats: {{"yxTotal", 100}, {"ycTotal", 200}, {"yxPass", 50}, ...}
    static void exportCoherenceReport(const QString &filePath, QTableWidget *table,
                                       const QVariantMap &stats);

    /// 导出文件校验报告（数据表 + 按等级汇总）
    static void exportValidationReport(const QString &filePath, QTableWidget *table,
                                       const QVariantMap &stats);

    /// 导出验收报告（汇总页 + 失败/可疑明细页）
    static void exportAcceptanceReport(const QString &filePath, QTableWidget *table,
                                       const QVariantMap &stats);

    // ---- 保留：原接口，内部改为调用灵活解析 ----
    QList<XlsxPoint> getYXPoints(const QString &filePath);
    QList<XlsxPoint> getYCPoints(const QString &filePath);

    // ---- 新增：灵活解析主站点表 ----
    /// 自动检测表结构并解析遥信/遥测数据
    QList<XlsxPointEx> parseFlexible(const QString &filePath, bool isYX);

    /// 自动检测表结构并解析遥控表（"遥控表/遥控" sheet，点号=序号）
    QList<XlsxPointEx> parseFlexibleControl(const QString &filePath);

    /// 一次性打开工作簿解析 遥信/遥测/遥控 三张表
    /// （避免对同一 xlsx 重复解压解析，主站点表导入使用）
    static bool parseAll(const QString &filePath,
                         QList<XlsxPointEx> *yxList,
                         QList<XlsxPointEx> *ycList,
                         QList<XlsxPointEx> *ykList,
                         const std::function<void(int, int)> &progress = {});

private:
    /// 列映射配置
    struct ColumnMap {
        int headerRow = 0;      // 表头行号（1-based）
        int dataStartRow = 0;   // 数据起始行号
        int colId      = -1;    // 点号列
        int colBay     = -1;    // 间隔/回路列
        int colSignal  = -1;    // 信号名列
        int colDevice  = -1;    // 装置列
        int colCategory= -1;    // 信号分类列
        int colRatio   = -1;    // 二次变比列
    };

    /// 检测表结构
    static ColumnMap detectLayout(QXlsx::Document &xlsx, const QString &sheetName);

    /// 按关键词查找 Sheet（模糊匹配）
    static QString findSheetByKeyword(const QStringList &sheetNames,
                                      const QStringList &keywords);

    /// 按关键词匹配 Sheet 并灵活解析（遥信/遥测/遥控共用主体）；
    /// progress 在行级每 200 行回调一次，保证大表解析期间界面可响应
    static QList<XlsxPointEx> parseSheetFlexible(QXlsx::Document &xlsx,
                                                 const QStringList &keywords,
                                                 const std::function<void(int, int)> &progress = {});
};
