#ifndef POWERPOINTENGINEPRO_H
#define POWERPOINTENGINEPRO_H

#include <QString>
#include <QStringList>
#include <QVector>

struct PowerSemantic
{
    QString station;
    QString voltage;
    QString line;
    QString bay;
    QString device;
    QString state;
    QString phase;
    QString type;
    QString raw;
};

struct MatchResult
{
    QString master;
    QString slave;
    double score = 0;
};

class PowerPointEnginePro
{
public:

    // 初始化（必须调用）
    static void init();

    // 解析
    static PowerSemantic parse(const QString& name);

    // 单点匹配
    static double match(const QString& a,const QString& b);

    // 自动对点
    static QVector<MatchResult> autoMatch(
            const QStringList& master,
            const QStringList& slave);

private:

    // 最大匹配分词
    static QStringList tokenizeMM(const QString& text);

    // 编辑距离
    static int levenshtein(const QString& a,const QString& b);

    // 字符串相似度
    static double similarity(const QString& a,const QString& b);
};

#endif