#include "iec103point.h"

void Iec103PointTable::clear()
{
    m_points.clear();
    m_index.clear();
}

void Iec103PointTable::addPoint(const Iec103Point &point)
{
    const quint16 key = point.funInfKey();
    // 同地址重复添加时覆盖旧点（点表以 FUN+INF 唯一）
    const int existing = m_index.value(key, -1);
    if (existing >= 0) {
        m_points[existing] = point;
    } else {
        m_index.insert(key, m_points.size());
        m_points.append(point);
    }
}

bool Iec103PointTable::removePoint(int fun, int inf)
{
    const quint16 key = static_cast<quint16>((static_cast<quint16>(fun) << 8) | (inf & 0xFF));
    const int existing = m_index.value(key, -1);
    if (existing < 0)
        return false;

    m_points.remove(existing);
    m_index.remove(key);
    // 移除后重建索引（点表规模通常较小，重建开销可忽略）
    m_index.clear();
    for (int i = 0; i < m_points.size(); ++i)
        m_index.insert(m_points[i].funInfKey(), i);
    return true;
}

const Iec103Point *Iec103PointTable::find(int fun, int inf) const
{
    const quint16 key = static_cast<quint16>((static_cast<quint16>(fun) << 8) | (inf & 0xFF));
    const int idx = m_index.value(key, -1);
    if (idx < 0 || idx >= m_points.size())
        return nullptr;
    return &m_points[idx];
}

Iec103Point Iec103PointTable::pointAt(int fun, int inf) const
{
    const Iec103Point *p = find(fun, inf);
    return p ? *p : Iec103Point();
}
