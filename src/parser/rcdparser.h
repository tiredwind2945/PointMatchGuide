#pragma once

/******************************************************************************
* RCD文件解析器
* 负责解析 RCD 文件，提取遥信、遥测、遥调、遥控等信息，并提供接口供外部获取这些信息
* 这里解析的RCD文件相当于一个转发点表，从其中提取遥信遥测信息
*  
* 合并计算量解析逻辑：
* 1.根据<遥信转发信息>或者<遥测转发信息>中的reference列的内容，找到<合并计算生成量>中同名的alias列对应的行；
* 2.根据第一步中找到的<合并计算生成量>那一行对应的expression列的内容（以|分隔），获取这个expression中的那几个OPXXX或者是DTSXXX的字符串；
* 3.根据这几个字符串，如果是OPXXX，再找<合并计算参与量信息>中对应的那几行，把那几行的reference全部放进数组里；如果是DTSXXX，那就去<合并计算生成量>中找alias列对应的行，再回到第2步继续找；
* *****************************************************************************/

#include <QVector>
#include <QMap>
#include <QFile>
#include <QTextStream>
#include <QDebug>
#include <QSet>

// 修改解析器实例布局时同步递增；调用单元用静态断言防止增量构建混用旧布局。
inline constexpr int RCD_PARSER_ABI_VERSION = 2;


struct YXInfo {
    int sn;                         // 序号
    int yxNo;                       // 遥信点号
    QString reference;              // 61850路径名
    QString des;                    // 中文描述
    QString alias;                  // 别名
    QString type;                   // 遥信类型
    QString negative;               // 极性
    bool timeTag;                   // 是否带时标
    QString priv;                   // 私有信息
    QStringList mergedReferences;   // 展开后的所有参与量的reference列表，逗号分隔
};

struct YCInfo {
    int sn;                         // 序号
    int ycNo;                       // 遥测点号
    QString reference;              // 61850路径名
    QString des;                    // 中文描述
    QString alias;                  // 别名
    QString type;                   // 遥测类型
    bool timeTag;                   // 是否带时标
    double factor;                  // 系数
    double offset;                  // 基准值
    double threshold;               // 死区
    QString priv;                   // 私有信息
    QStringList mergedReferences;   // 展开后的所有参与量的reference列表，逗号分隔
};

/// RCD 遥控转发点。
struct YKInfo {
    int sn = 0;                      // 序号
    int ykNo = 0;                    // 遥控点号
    QString reference;               // 61850 路径名
    QString des;                     // 中文描述
    QString type;                    // 遥控类型
    int overtime = 0;                // 遥控超时（毫秒）
    QString controlMode;              // 遥控模式
    QString associatedLockPoint;      // 关联闭锁遥信
    QString associatedLockState;      // 关联闭锁状态
    QString priv;                    // 私有信息
};

/// RCD 遥调转发点。
struct YTInfo {
    int sn = 0;                      // 序号
    int ytNo = 0;                    // 遥调点号
    QString reference;               // 61850 路径名
    QString des;                     // 中文描述
    QString type;                    // 遥调类型
    double factor = 0.0;             // 系数
    double offset = 0.0;             // 基准值
    int overtime = 0;                // 遥调超时（毫秒）
    QString controlMode;              // 遥调模式
    QString associatedPoint;          // 关联遥测点
    QString priv;                    // 私有信息
};


class RcdParser
{
public:
    static bool isValidFile(const QString& filePath);
    bool parse(const QString& filePath);

    QVector<YXInfo> yxList() const { return m_yxList; }
    QVector<YCInfo> ycList() const { return m_ycList; }
    QVector<YKInfo> ykList() const { return m_ykList; }
    QVector<YTInfo> ytList() const { return m_ytList; }

private:
    enum Section {
        None,
        YX,
        YC,
        YK,
        YT,
        Generate,      // 合并计算生成量
        Participate    // 合并计算参与量信息
    };

    Section m_currentSection = None;

    QStringList m_headers;   // 当前表头
    QVector<YXInfo> m_yxList;
    QVector<YCInfo> m_ycList;
    QVector<YKInfo> m_ykList;
    QVector<YTInfo> m_ytList;

    QMap<QString, QString> m_generateMap;               // 合并计算生成量 alias -> expression
    QMultiMap<QString, QString> m_participateMap;       // 合并计算参与量 alias -> reference (可能多条)

    void parseHeader(const QString& line);
    bool parseData(const QString& line);
    void resolveAlias(const QString &alias, QStringList &result, QSet<QString> &visited);
    void expandAllMergedReferences();                   // 展开所有合并计算生成量的参与量信息
};
