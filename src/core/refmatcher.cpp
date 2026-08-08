#include "refmatcher.h"

namespace RefMatcher
{

QString normalizeRcdRef(const QString &ref)
{
    if (!ref.contains('$') || ref.count('$') <= 3)
        return ref;
    int pos = -1;
    for (int i = 0; i < 3; ++i)
        pos = ref.indexOf('$', pos + 1);
    QString suffix = ref.mid(pos + 1);
    suffix.replace('$', '.');
    return ref.left(pos) + '$' + suffix;
}

QString extractLikePrefix(const QString &ref)
{
    if (!ref.contains('$'))
        return {};
    const QStringList parts = ref.split('$');
    if (parts.size() < 4)
        return {};
    QString base = parts[0] + '$' + parts[1] + '$' + parts[2];
    if (!parts[3].isEmpty())
        base += '.' + parts[3];
    return base;
}

bool scdContains(const QSet<QString> &scdRefs, const QString &rcdRef)
{
    if (scdRefs.contains(rcdRef))
        return true;
    const QString norm = normalizeRcdRef(rcdRef);
    if (norm != rcdRef && scdRefs.contains(norm))
        return true;
    const QString prefix = extractLikePrefix(rcdRef);
    if (prefix.isEmpty())
        return false;
    for (const auto &ref : scdRefs)
        if (ref.startsWith(prefix))
            return true;
    return false;
}

} // namespace RefMatcher
