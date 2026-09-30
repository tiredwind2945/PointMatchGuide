#include "projectdata/matching/powerdictmanager.h"
#include <QFile>
#include <QTextStream>

PowerDictManager& PowerDictManager::instance()
{
    static PowerDictManager inst;
    return inst;
}

void PowerDictManager::loadFromResources()
{
    // 旧校验批次退出与新批次启动可能重叠，禁止读取期间再次修改容器。
    std::call_once(m_loadOnce, [this] {
        loadSet(":/dict/device.dict", deviceSet);
        loadSet(":/dict/state.dict", stateSet);
        loadSet(":/dict/phase.dict", phaseSet);
        loadSet(":/dict/measure.dict", measureSet);
        loadSynonym(":/dict/synonym.dict");
    });
}

void PowerDictManager::loadSet(const QString& file,QSet<QString>& set)
{
    QFile f(file);
    if(!f.open(QIODevice::ReadOnly)) return;

    QTextStream in(&f);
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    in.setCodec("UTF-8");
#endif // Qt 6 QTextStream defaults to UTF-8.
    while(!in.atEnd())
    {
        QString line = in.readLine().trimmed();
        if(!line.isEmpty())
            set.insert(line);
    }
}

void PowerDictManager::loadSynonym(const QString& file)
{
    QFile f(file);
    if(!f.open(QIODevice::ReadOnly)) return;

    QTextStream in(&f);
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    in.setCodec("UTF-8");
#endif // Qt 6 QTextStream defaults to UTF-8.
    while(!in.atEnd())
    {
        QString line = in.readLine().trimmed();
        if(line.contains("="))
        {
            auto parts = line.split("=");
            synonymMap[parts[0]] = parts[1];
        }
    }
}

bool PowerDictManager::isDevice(const QString& w) const { return deviceSet.contains(w); }
bool PowerDictManager::isState(const QString& w) const { return stateSet.contains(w); }
bool PowerDictManager::isPhase(const QString& w) const { return phaseSet.contains(w); }
bool PowerDictManager::isMeasure(const QString& w) const { return measureSet.contains(w); }

QString PowerDictManager::normalize(const QString& w) const
{
    if(synonymMap.contains(w))
        return synonymMap[w];
    return w;
}
