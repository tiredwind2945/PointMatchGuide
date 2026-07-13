#include "powerpointenginepro.h"
#include "powerdictmanager.h"

#include <QRegularExpression>
#include <QFuture>
#include <QFutureWatcher>
#include <QtConcurrent/QtConcurrent>

// ================= 初始化 =================
void PowerPointEnginePro::init()
{
    // 目前不需要额外初始化
}

// ================= 最大匹配分词 =================
QStringList PowerPointEnginePro::tokenizeMM(const QString& text)
{
    QStringList result;
    auto& dict = PowerDictManager::instance();

    int i = 0;

    while(i < text.length())
    {
        QString best;

        // 最大长度 6（经验值）
        for(int len = 6; len > 0; --len)
        {
            if(i + len > text.length()) continue;

            QString sub = text.mid(i,len);

            if(dict.isDevice(sub) ||
               dict.isState(sub) ||
               dict.isPhase(sub) ||
               dict.isMeasure(sub))
            {
                best = sub;
                break;
            }
        }

        if(best.isEmpty())
            best = text.mid(i,1);

        result << best;
        i += best.length();
    }

    return result;
}

// ================= 编辑距离 =================
int PowerPointEnginePro::levenshtein(const QString& a,const QString& b)
{
    int n=a.size(), m=b.size();
    QVector<QVector<int>> dp(n+1, QVector<int>(m+1));

    for(int i=0;i<=n;i++) dp[i][0]=i;
    for(int j=0;j<=m;j++) dp[0][j]=j;

    for(int i=1;i<=n;i++)
        for(int j=1;j<=m;j++)
        {
            int cost = (a[i-1]==b[j-1])?0:1;

            dp[i][j] = std::min({
                dp[i-1][j]+1,
                dp[i][j-1]+1,
                dp[i-1][j-1]+cost
            });
        }

    return dp[n][m];
}

double PowerPointEnginePro::similarity(const QString& a,const QString& b)
{
    int d = levenshtein(a,b);
    int maxLen = qMax(a.size(),b.size());

    if(maxLen == 0) return 1.0;

    return 1.0 - (double)d/maxLen;
}

// ================= 解析 =================
PowerSemantic PowerPointEnginePro::parse(const QString& name)
{
    PowerSemantic s;
    s.raw = name;

    QString text = name;
    auto& dict = PowerDictManager::instance();

    // ===== 电压 =====
    QRegularExpression vRe("(\\d+)(kV|KV)");
    auto mv = vRe.match(text);
    if(mv.hasMatch())
    {
        s.voltage = mv.captured(0);
        text.remove(s.voltage);
    }

    // ===== 线路 =====
    QRegularExpression lineRe("(\\d+线)");
    auto ml = lineRe.match(text);
    if(ml.hasMatch())
    {
        s.line = ml.captured(1);
        text.remove(s.line);
    }

    // ===== 间隔 =====
    QRegularExpression bayRe("(\\d{3,4})");
    auto mb = bayRe.match(text);
    if(mb.hasMatch())
    {
        s.bay = mb.captured(1);
        text.remove(s.bay);
    }

    // ===== 分词 =====
    auto tokens = tokenizeMM(text);

    for(const auto& t : tokens)
    {
        QString norm = dict.normalize(t);

        if(dict.isDevice(norm))
            s.device = norm;

        else if(dict.isState(norm))
            s.state = norm;

        else if(dict.isPhase(norm))
            s.phase = norm;

        else if(dict.isMeasure(norm))
            s.type = "遥测";

        else
            s.station += norm;
    }

    return s;
}

// ================= 匹配 =================
double PowerPointEnginePro::match(const QString& a,const QString& b)
{
    auto pa = parse(a);
    auto pb = parse(b);

    double score = 0;

    if(pa.bay == pb.bay && !pa.bay.isEmpty()) score += 0.25;
    if(pa.line == pb.line && !pa.line.isEmpty()) score += 0.15;
    if(pa.device == pb.device && !pa.device.isEmpty()) score += 0.20;
    if(pa.state == pb.state && !pa.state.isEmpty()) score += 0.15;
    if(pa.phase == pb.phase && !pa.phase.isEmpty()) score += 0.05;

    // 站名：一方有站名另一方没有时不扣分，都有且相同则加分
    if(!pa.station.isEmpty() && !pb.station.isEmpty()) {
        double stSim = PowerPointEnginePro::similarity(pa.station, pb.station);
        if(stSim > 0.5) score += 0.15;
    }

    // 字符串相似度兜底（处理词典未覆盖词导致语义分偏低的情况）
    score += similarity(a,b) * 0.40;

    return score;
}

// ================= 自动对点 =================
QVector<MatchResult> PowerPointEnginePro::autoMatch(
        const QStringList& master,
        const QStringList& slave)
{
    QVector<MatchResult> results(master.size());

    QtConcurrent::blockingMap(results, [&](MatchResult &r)
    {
        int idx = &r - results.data();
        QString m = master[idx];

        double bestScore = 0;
        QString best;

        for(const auto& s : slave)
        {
            double sc = match(m,s);

            if(sc > bestScore)
            {
                bestScore = sc;
                best = s;
            }
        }

        if(bestScore > 0.6)
        {
            r.master = m;
            r.slave = best;
            r.score = bestScore;
        }
    });

    return results;
}