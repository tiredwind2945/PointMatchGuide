#pragma once

#include <QHash>
#include <QString>
#include <QVector>

struct MmsPointReference
{
    QString iedName;
    QString reference;
};

/// 将 MMS Write/控制引用定位到工程引用，不保存模拟值或界面状态。
class MmsReferenceIndex
{
public:
    void loadPoints(QVector<MmsPointReference> points);
    /// 未匹配时返回原引用；候选顺序及同候选首行优先保持原匹配语义。
    QString normalize(const QString &reference) const;

private:
    int findRow(const QString &reference) const;

    QVector<MmsPointReference> m_points;
    QHash<QString, int> m_rows;
};
