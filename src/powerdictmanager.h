#ifndef POWERDICTMANAGER_H
#define POWERDICTMANAGER_H

#include <QSet>
#include <QHash>
#include <QString>

class PowerDictManager
{
public:

    static PowerDictManager& instance();

    /// 从 Qt 资源（:/dict/*.dict）加载词典，随程序打包、不依赖运行目录
    void loadFromResources();

    bool isDevice(const QString& w) const;
    bool isState(const QString& w) const;
    bool isPhase(const QString& w) const;
    bool isMeasure(const QString& w) const;

    QString normalize(const QString& w) const;

private:

    QSet<QString> deviceSet;
    QSet<QString> stateSet;
    QSet<QString> phaseSet;
    QSet<QString> measureSet;

    QHash<QString,QString> synonymMap;

    void loadSet(const QString& file,QSet<QString>& set);
    void loadSynonym(const QString& file);
};

#endif
