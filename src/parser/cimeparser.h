#pragma once

#include <QObject>
#include <QString>
#include <QMap>
#include <QList>

/**
 * CIMEParser
 * 解析 CIME 文本文件中的：
 *   <Substation::SB>
 *   <FesYC::SB>
 *   <FesYX::SB>
 */

struct FesPoint
{
    QString mRID;
    QString name;
    double factor1 = 0.0;
    double base = 0.0;
};

struct Substation
{
    QString mRID;
    QString name;
    QString pathName;
    QList<FesPoint> ycPoints;
    QList<FesPoint> yxPoints;
};

class CIMEParser : public QObject
{
    Q_OBJECT
public:
    explicit CIMEParser(QObject *parent = nullptr);

    static bool isValidFile(const QString &filePath);
    bool parseFile(const QString &filePath, QString *errorOut = nullptr);

    const QMap<QString, Substation>& substations() const;

private:
    bool tryParse(const QString &filePath, const QString &encoding);
    QMap<QString, Substation> m_substations;
};
