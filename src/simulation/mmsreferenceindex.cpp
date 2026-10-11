#include "mmsreferenceindex.h"

#include <QStringList>
#include <algorithm>
#include <utility>

void MmsReferenceIndex::loadPoints(QVector<MmsPointReference> points)
{
    std::sort(points.begin(), points.end(),
              [](const MmsPointReference &a, const MmsPointReference &b) {
                  if (a.iedName != b.iedName) return a.iedName < b.iedName;
                  return a.reference < b.reference;
              });
    m_points = std::move(points);
    m_rows.clear();
    m_rows.reserve(m_points.size() * 4);
    for (int i = 0; i < m_points.size(); ++i) {
        const auto &point = m_points.at(i);
        const auto &ref = point.reference;
        if (!ref.isEmpty() && !m_rows.contains(ref))
            m_rows.insert(ref, i);
        const QString stripped = ref.startsWith(point.iedName)
            ? ref.mid(point.iedName.size()) : ref;
        if (!stripped.isEmpty() && !m_rows.contains(stripped))
            m_rows.insert(stripped, i);
    }
}

QString MmsReferenceIndex::normalize(const QString &reference) const
{
    const int row = findRow(reference);
    return row < 0 ? reference : m_points.at(row).reference;
}

int MmsReferenceIndex::findRow(const QString &p6Ref) const
{
    if (p6Ref.isEmpty())
        return -1;

    // 控制回写可能带 Oper/SBOw/Cancel；FCDA 则可能是 DO、DO$ 或 stVal。
    QString base = p6Ref;
    for (const QString &leaf : {"$Oper", "$SBOw", "$Cancel"}) {
        if (base.endsWith(leaf)) {
            base = base.left(base.size() - leaf.size());
            break;
        }
    }

    QStringList candidates;
    candidates.append(base);
    if (!base.endsWith('$'))
        candidates.append(base + "$");
    candidates.append(base + "$stVal");
    if (base.endsWith("$cVal$mag$f"))
        candidates.append(base.left(base.size() - 11) + "$stVal");
    else if (base.endsWith("$mag$f"))
        candidates.append(base.left(base.size() - 6) + "$stVal");
    else if (base.endsWith("$setMag$f")) {
        const QString doLevel = base.left(base.size() - 8);
        candidates.append(doLevel + "$setMag");
        candidates.append(doLevel);
        candidates.append(doLevel + "$");
    }

    for (const QString &candidate : candidates) {
        const QString normalized = QString(candidate).replace('.', '$');
        const auto exact = m_rows.constFind(candidate);
        if (normalized != candidate) {
            const auto alternate = m_rows.constFind(normalized);
            if (exact != m_rows.constEnd() && alternate != m_rows.constEnd())
                return qMin(exact.value(), alternate.value());
            if (alternate != m_rows.constEnd())
                return alternate.value();
        }
        if (exact != m_rows.constEnd())
            return exact.value();
    }
    return -1;
}
