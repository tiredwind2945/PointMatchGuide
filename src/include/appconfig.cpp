#include "appconfig.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QSettings>
#include <QStandardPaths>
#include <QDebug>

AppConfig& AppConfig::instance()
{
    static AppConfig inst;
    return inst;
}

bool AppConfig::init()
{
#ifdef Q_OS_WIN
    QString base = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
#else
    QString base = QDir::homePath() + "/.config";
#endif
    m_configDir = base + "/PointMatchTool/";

    QDir dir(m_configDir);
    if (!dir.exists()) {
        if (!dir.mkpath(".")) {
            qCritical() << "Failed to create config directory:" << m_configDir;
            return false;
        }
    }

    loadRecentProjects();
    qDebug() << "AppConfig initialized:" << m_configDir;
    return true;
}

QString AppConfig::defaultProjectsDir() const
{
    QString dir = m_configDir + "projects/";
    QDir d(dir);
    if (!d.exists())
        d.mkpath(".");
    return dir;
}

QString AppConfig::value(const QString &key, const QString &defaultValue) const
{
    QSettings settings(m_configDir + "config.ini", QSettings::IniFormat);
    return settings.value(key, defaultValue).toString();
}

void AppConfig::setValue(const QString &key, const QString &value)
{
    QSettings settings(m_configDir + "config.ini", QSettings::IniFormat);
    settings.setValue(key, value);
    settings.sync();
}

// ---- 最近工程 ----

void AppConfig::pushRecentProject(const QString &projectDir)
{
    // 去重：如果已存在则移到最前
    m_recentProjects.removeAll(projectDir);
    m_recentProjects.prepend(projectDir);

    // 最多保留 10 个
    while (m_recentProjects.size() > 10)
        m_recentProjects.removeLast();

    saveRecentProjects();
}

void AppConfig::clearRecentProjects()
{
    m_recentProjects.clear();
    saveRecentProjects();
}

void AppConfig::loadRecentProjects()
{
    QFile file(m_configDir + "recent_projects.json");
    if (!file.open(QIODevice::ReadOnly))
        return;

    QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    file.close();

    if (!doc.isArray())
        return;

    const QJsonArray arr = doc.array();
    m_recentProjects.clear();
    for (const auto &val : arr) {
        if (val.isString())
            m_recentProjects.append(val.toString());
    }
}

void AppConfig::saveRecentProjects()
{
    QJsonArray arr;
    for (const auto &dir : qAsConst(m_recentProjects))
        arr.append(dir);

    QFile file(m_configDir + "recent_projects.json");
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        qWarning() << "Failed to write recent_projects.json";
        return;
    }
    file.write(QJsonDocument(arr).toJson());
    file.close();
}
