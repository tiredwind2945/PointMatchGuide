#include "projectdata/matching/powerpointenginepro.h"
#include "projectdata/matching/powerdictmanager.h"

#include <QRegularExpression>
#include <QVector>
#include <algorithm>

namespace
{
struct PowerSemantic
{
    QString line;
    QString bay;
    QString device;
    QString state;
    QString phase;
};

int levenshtein(const QString& a, const QString& b)
{
    const auto& shorter = a.size() <= b.size() ? a : b;
    const auto& longer = a.size() <= b.size() ? b : a;
    const int n = shorter.size(), m = longer.size();
    if (n == 0)
        return m;
    // 每行只依赖上一行；沿较短字符串分配，保留 UTF-16 字符比较语义。
    QVector<int> previous(n + 1), current(n + 1);
    for (int j = 0; j <= n; ++j)
        previous[j] = j;
    for (int i = 1; i <= m; ++i)
    {
        current[0] = i;
        for (int j = 1; j <= n; ++j)
        {
            const int cost = longer[i - 1] == shorter[j - 1] ? 0 : 1;
            current[j] = std::min({ previous[j] + 1, current[j - 1] + 1, previous[j - 1] + cost });
        }
        previous.swap(current);
    }
    return previous[n];
}

double similarity(const QString& a,const QString& b)
{
    int d = levenshtein(a,b);
    int maxLen = qMax(a.size(),b.size());

    if(maxLen == 0) return 1.0;

    return 1.0 - (double)d/maxLen;
}

PowerSemantic parse(const QString& name)
{
    PowerSemantic s;

    QString text = name;
    auto& dict = PowerDictManager::instance();

    // ===== 电压 =====
    static const QRegularExpression vRe(QStringLiteral("(\\d+)(kV|KV)"));
    auto mv = vRe.match(text);
    if(mv.hasMatch())
    {
        text.remove(mv.captured(0));
    }

    // ===== 线路 =====
    static const QRegularExpression lineRe(QStringLiteral("(\\d+线)"));
    auto ml = lineRe.match(text);
    if(ml.hasMatch())
    {
        s.line = ml.captured(1);
        text.remove(s.line);
    }

    // ===== 间隔 =====
    static const QRegularExpression bayRe(QStringLiteral("(\\d{3,4})"));
    auto mb = bayRe.match(text);
    if(mb.hasMatch())
    {
        s.bay = mb.captured(1);
        text.remove(s.bay);
    }

    // ===== 分词 =====
    int i = 0;
    while (i < text.length())
    {
        QString best;
        // 保持原有最长六字符的词典匹配，未知字符逐个处理。
        for (int len = 6; len > 0; --len)
        {
            if (i + len > text.length())
                continue;
            const auto sub = text.mid(i, len);
            if (dict.isDevice(sub) || dict.isState(sub) || dict.isPhase(sub) || dict.isMeasure(sub))
            {
                best = sub;
                break;
            }
        }
        if (best.isEmpty())
            best = text.mid(i, 1);
        i += best.length();
        const auto norm = dict.normalize(best);

        if(dict.isDevice(norm))
            s.device = norm;

        else if(dict.isState(norm))
            s.state = norm;

        else if(dict.isPhase(norm))
            s.phase = norm;
    }

    return s;
}
}

// ================= 匹配 =================
double PowerPointEnginePro::match(const QString& a,const QString& b)
{
    auto pa = parse(a);
    auto pb = parse(b);

    double score = 0;

    if(pa.bay == pb.bay && !pa.bay.isEmpty()) score += 0.15;
    if(pa.line == pb.line && !pa.line.isEmpty()) score += 0.10;
    if(pa.device == pb.device && !pa.device.isEmpty()) score += 0.10;
    if(pa.state == pb.state && !pa.state.isEmpty()) score += 0.05;
    if(pa.phase == pb.phase && !pa.phase.isEmpty()) score += 0.05;

    // 字符串相似度兜底
    score += similarity(a,b) * 0.80;

    return score;
}
